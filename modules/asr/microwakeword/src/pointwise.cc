#include "tensorflow/lite/micro/kernels/conv.h"
#include "tensorflow/lite/micro/kernels/kernel_util.h"
#include "tensorflow/lite/kernels/internal/common.h"
#include "xmath/xmath.h"

// The streaming model's pointwise convolutions produce one vector. Use the
// XS3 matrix kernel for supported shapes, preserving TFLM's requantization.
static TfLiteStatus eval(TfLiteContext *context, TfLiteNode *node) {
    const auto *in = tflite::micro::GetEvalInput(context, node, 0);
    const auto *weights = tflite::micro::GetEvalInput(context, node, 1);
    auto *out = tflite::micro::GetEvalOutput(context, node, 0);
    const auto &op = *static_cast<const tflite::OpDataConv *>(node->user_data);
    const auto *dims = weights->dims;
    const int rows = dims->data[0], cols = dims->data[3];
    if (in->type != kTfLiteInt8 || weights->type != kTfLiteInt8 || out->type != kTfLiteInt8 ||
        dims->data[1] != 1 || dims->data[2] != 1 || cols > 64 || cols % 32 ||
        rows > 64 || rows % 16 || op.filter_zero_point != 0 ||
        in->dims->data[0] != 1 || in->dims->data[1] != 1 || in->dims->data[2] != 1 ||
        in->dims->data[3] != cols || out->dims->data[1] != 1 || out->dims->data[2] != 1 ||
        node->inputs->size != 3 || node->inputs->data[2] < 0 ||
        (reinterpret_cast<uintptr_t>(weights->data.int8) & 3)) {
        return tflite::Register_CONV_2D().invoke(context, node);
    }
    const auto *bias = tflite::micro::GetEvalInput(context, node, 2);
    alignas(8) int16_t centered[64];
    alignas(8) int32_t acc[64];
    alignas(8) int8_t scratch[64];
    for (int i = 0; i < cols; ++i) centered[i] = in->data.int8[i] - op.input_zero_point;
    mat_mul_s8_x_s16_yield_s32(acc, weights->data.int8, centered, rows, cols, scratch);
    for (int i = 0; i < rows; ++i) {
        int32_t value = tflite::MultiplyByQuantizedMultiplier(acc[i] + bias->data.i32[i],
            op.per_channel_output_multiplier[i], op.per_channel_output_shift[i]) + op.output_zero_point;
        out->data.int8[i] = std::max(op.output_activation_min, std::min(op.output_activation_max, value));
    }
    return kTfLiteOk;
}

TFLMRegistration mww_pointwise_conv() {
    auto registration = tflite::Register_CONV_2D();
    registration.invoke = eval;
    return registration;
}
