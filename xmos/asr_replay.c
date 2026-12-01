// XS3 simulator regression: replay mono signed 16-bit, 16 kHz PCM from stdin.
#include "asr.h"
#include <string.h>
#include <xcore/hwtimer.h>

extern const unsigned char mww_arya_model[];
static unsigned char storage[65536] __attribute__((aligned(8)));
static int allocated;
__attribute__((fptrgroup("devmem_malloc_fptr_grp")))
static void *acquire(size_t n) {
    if (allocated || n > sizeof(storage)) return NULL;
    allocated = 1;
    return storage;
}
__attribute__((fptrgroup("devmem_free_fptr_grp")))
static void release(void *p) {
    if (p == storage) allocated = 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    devmem_manager_t memory = {.malloc = acquire, .free = release};
#ifdef MWW_UPLOAD_REPLAY
    // stdin: little-endian model size, model bytes, then optional PCM bricks.
    static uint8_t uploaded[65536] __attribute__((aligned(8)));
    uint32_t size;
    if (fread(&size, sizeof(size), 1, stdin) != 1 || size < 12 || size > sizeof(uploaded) ||
        fread(uploaded, 1, size, stdin) != size) return 1;
    int32_t *model = (int32_t *)uploaded;
#else
    int32_t *model = (int32_t *)mww_arya_model;
#endif
    asr_port_t ctx = asr_init(model, NULL, &memory);
    if (!ctx) return 1;
    asr_printf("microWakeWord initialized\n");
    int16_t brick[240] = {0};
    asr_result_t event;
    for (int i = 0; i < 12; ++i) {
        unsigned start = get_reference_time();
        if (asr_process(ctx, brick, 240) || asr_get_result(ctx, &event) || event.id) return 2;
        if (i == 3 || i == 4) asr_printf("silence brick %d: %u ticks\n", i, get_reference_time() - start);
    }
    if (asr_reset(ctx)) return 3;
    unsigned frames = 0, longest = 0, detections = 0;
    while (fread(brick, sizeof(*brick), 240, stdin) == 240) {
        unsigned start = get_reference_time();
        if (asr_process(ctx, brick, 240) || asr_get_result(ctx, &event)) return 4;
        unsigned elapsed = get_reference_time() - start;
        if (elapsed > longest) longest = elapsed;
        ++frames;
        if (event.id) {
            ++detections;
            asr_printf("keyword %u score %u end %d\n", event.id, event.score, event.end_index);
        }
    }
    asr_printf("%u frames, %u detections, max %u reference ticks\n", frames, detections, longest);
    return asr_release(ctx) || allocated;
}
