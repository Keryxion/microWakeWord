#include "asr.h"
#include "frontend.h"
#include "runtime.h"
#include <limits.h>
#include <string.h>

enum { arena_bytes = 32768, scores_per_event = 5, stride_samples = 480 };
typedef struct {
    devmem_manager_t *memory;
    struct mww_frontend frontend;
    void *runtime;
    uint8_t scores[scores_per_event];
    unsigned next_score, count, active;
    uint64_t samples;
    asr_result_t result;
} context_t;

static size_t required_bytes(void) {
    return sizeof(context_t) + mww_runtime_size() + arena_bytes + 30;
}

asr_port_t asr_init(int32_t *model, int32_t *grammar, devmem_manager_t *memory) {
    if (!memory || !model || grammar) return NULL;
    context_t *c = devmem_malloc(memory, required_bytes());
    if (!c) return NULL;
    memset(c, 0, sizeof(*c));
    c->memory = memory;
    uintptr_t storage = ((uintptr_t)(c + 1) + 15) & ~(uintptr_t)15;
    uintptr_t arena = (storage + mww_runtime_size() + 15) & ~(uintptr_t)15;
    c->runtime = mww_runtime_init((void *)storage, (uint8_t *)arena, arena_bytes, model);
    if (!c->runtime) {
        asr_printf("microWakeWord interpreter initialization failed\n");
        devmem_free(memory, c);
        return NULL;
    }
    mww_frontend_init(&c->frontend);
    return c;
}

asr_error_t asr_get_attributes(asr_port_t *ctx, asr_attributes_t *attributes) {
    if (!ctx || !attributes) return ASR_INVALID_PARAMETER;
    *attributes = (asr_attributes_t){240, "mww-1", "arya-v2", required_bytes(), NULL};
    return ASR_OK;
}

static void record_score(context_t *c, uint8_t score) {
    c->scores[c->next_score] = score;
    c->next_score = (c->next_score + 1) % scores_per_event;
    if (c->count < scores_per_event) ++c->count;
    unsigned sum = 0;
    for (unsigned i = 0; i < c->count; ++i) sum += c->scores[i];
    // Manifest cutoff 0.91, output quantization 1/256.
    unsigned active = c->count == scores_per_event && sum * 100 >= 91 * 256 * scores_per_event;
    if (active && !c->active) {
        int32_t end = c->samples > INT32_MAX ? INT32_MAX : (int32_t)c->samples;
        c->result = (asr_result_t){.id = 1, .score = sum / scores_per_event,
            .end_index = end, .start_index = end - scores_per_event * stride_samples,
            .duration = scores_per_event * stride_samples};
    }
    c->active = active;
}

asr_error_t asr_process(asr_port_t *ctx, int16_t *audio, size_t samples) {
    context_t *c = (context_t *)ctx;
    if (!c || !audio || samples != 240) return ASR_INVALID_PARAMETER;
    c->result = (asr_result_t){0};
    while (samples) {
        size_t used;
        struct FrontendOutput frame = FrontendProcessSamples(&c->frontend.state, audio, samples, &used);
        if (!used) return ASR_ERROR;
        audio += used;
        samples -= used;
        c->samples += used;
        if (frame.size) {
            uint8_t score;
            int status = mww_runtime_step(c->runtime, frame.values, &score);
            if (status < 0) return ASR_ERROR;
            if (status > 0) record_score(c, score);
        }
    }
    return ASR_OK;
}

asr_error_t asr_get_result(asr_port_t *ctx, asr_result_t *result) {
    if (!ctx || !result) return ASR_INVALID_PARAMETER;
    *result = ((context_t *)ctx)->result;
    return ASR_OK;
}

asr_error_t asr_reset(asr_port_t *ctx) {
    context_t *c = (context_t *)ctx;
    if (!c) return ASR_INVALID_PARAMETER;
    FrontendReset(&c->frontend.state);
    c->result = (asr_result_t){0};
    c->samples = c->count = c->next_score = c->active = 0;
    return mww_runtime_reset(c->runtime) ? ASR_OK : ASR_ERROR;
}

asr_error_t asr_release(asr_port_t *ctx) {
    context_t *c = (context_t *)ctx;
    if (!c) return ASR_INVALID_PARAMETER;
    mww_runtime_destroy(c->runtime);
    devmem_free(c->memory, c);
    return ASR_OK;
}
