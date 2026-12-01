#include "asr.h"
#include "frontend.h"
#include "mww_settings.h"
#include "runtime.h"
#include <limits.h>
#include <string.h>

enum { arena_bytes = 32768, max_scores = 32, stride_samples = 480 };
typedef struct {
    devmem_manager_t *memory;
    struct mww_frontend frontend;
    void *runtime;
    uint8_t scores[max_scores];
    unsigned window, cutoff_q16;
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
    mww_settings(c, 59638, 5);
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
#ifdef VOICE_PE_MWW
    *attributes = (asr_attributes_t){240, "mww-1", "boot", required_bytes(), NULL};
#else
    *attributes = (asr_attributes_t){240, "mww-1", "arya-v2", required_bytes(), NULL};
#endif
    return ASR_OK;
}

void mww_settings(void *ctx, unsigned cutoff_q16, unsigned window) {
    context_t *c = ctx;
    c->window = window;
    c->cutoff_q16 = cutoff_q16;
}

static void record_score(context_t *c, uint8_t score) {
    c->scores[c->next_score] = score;
    c->next_score = (c->next_score + 1) % c->window;
    if (c->count < c->window) ++c->count;
    unsigned sum = 0;
    for (unsigned i = 0; i < c->count; ++i) sum += c->scores[i];
    // Scores are Q8, the manifest cutoff is Q16.
    unsigned active = c->count == c->window && sum * 256 >= c->cutoff_q16 * c->window;
    if (active && !c->active) {
        int32_t end = c->samples > INT32_MAX ? INT32_MAX : (int32_t)c->samples;
        c->result = (asr_result_t){.id = 1, .score = sum / c->window,
            .end_index = end, .start_index = end - c->window * stride_samples,
            .duration = c->window * stride_samples};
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
