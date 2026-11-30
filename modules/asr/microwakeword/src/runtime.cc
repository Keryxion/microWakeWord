#include "runtime.h"
#include <new>
#include <cmath>
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"

TFLMRegistration mww_pointwise_conv();

namespace {
struct Runtime {
    tflite::MicroMutableOpResolver<13> ops;
    alignas(tflite::MicroInterpreter) uint8_t interpreter_storage[sizeof(tflite::MicroInterpreter)];
    tflite::MicroInterpreter *interpreter = nullptr;
    TfLiteTensor *input = nullptr;
    TfLiteTensor *output = nullptr;
    int row = 0;

    bool init(uint8_t *arena, size_t bytes, const void *flatbuffer) {
        const auto *model = tflite::GetModel(flatbuffer);
        if (model->version() != TFLITE_SCHEMA_VERSION) return false;
        if (ops.AddCallOnce() || ops.AddVarHandle() || ops.AddReadVariable() ||
            ops.AddAssignVariable() || ops.AddReshape() || ops.AddConcatenation() ||
            ops.AddStridedSlice() || ops.AddConv2D(mww_pointwise_conv()) || ops.AddDepthwiseConv2D() ||
            ops.AddSplitV() || ops.AddFullyConnected() || ops.AddLogistic() ||
            ops.AddQuantize()) return false;
        auto *allocator = tflite::MicroAllocator::Create(arena, bytes);
        if (!allocator) return false;
        auto *vars = tflite::MicroResourceVariables::Create(allocator, 12);
        if (!vars) return false;
        interpreter = new (interpreter_storage) tflite::MicroInterpreter(model, ops, allocator, vars);
        if (interpreter->AllocateTensors() != kTfLiteOk) return false;
        input = interpreter->input(0);
        output = interpreter->output(0);
        return input && input->type == kTfLiteInt8 && input->dims->size == 3 &&
               input->dims->data[0] == 1 && input->dims->data[1] == 3 &&
               input->dims->data[2] == 40 && input->params.scale > 0 &&
               output && output->type == kTfLiteUInt8 && output->bytes == 1 &&
               output->params.zero_point == 0 && output->params.scale == 1.f / 256;
    }
    ~Runtime() {
        if (interpreter) interpreter->~MicroInterpreter();
    }
};
}

size_t mww_runtime_size() { return sizeof(Runtime); }
void *mww_runtime_init(void *storage, uint8_t *arena, size_t bytes, const void *model) {
    Runtime *r = new (storage) Runtime();
    if (r->init(arena, bytes, model)) return r;
    r->~Runtime();
    return nullptr;
}
void mww_runtime_destroy(void *runtime) { static_cast<Runtime *>(runtime)->~Runtime(); }
int mww_runtime_reset(void *runtime) {
    auto *r = static_cast<Runtime *>(runtime);
    r->row = 0;
    return r->interpreter->Reset() == kTfLiteOk;
}
int mww_runtime_step(void *runtime, const uint16_t *features, uint8_t *score) {
    auto *r = static_cast<Runtime *>(runtime);
    for (int i = 0; i < 40; ++i) {
        int value = static_cast<int>(features[i] * (0.0390625f / r->input->params.scale) + 0.5f)
                    + r->input->params.zero_point;
        r->input->data.int8[r->row * 40 + i] = value < -128 ? -128 : value > 127 ? 127 : value;
    }
    if (++r->row < 3) return 0;
    r->row = 0;
    if (r->interpreter->Invoke() != kTfLiteOk) return -1;
    *score = r->output->data.uint8[0];
    return 1;
}
