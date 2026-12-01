#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "asr.h"
#include "rtos_printf.h"

#if VPE_ASR_BEAMFORM
#include "beamform.h"
#endif

#include "model_upload.h"
#include "mww_settings.h"
enum { brick = 240 };
typedef struct {
    unsigned sequence;
    int16_t pcm[brick];
#if VPE_ASR_BEAMFORM
    int16_t mic0[brick];
#endif
} audio_block_t;

static QueueHandle_t queue;
static unsigned sequence;
static uint32_t last_event;

__attribute__((fptrgroup("devmem_malloc_fptr_grp")))
static void *allocate(size_t size) { return pvPortMalloc(size); }
__attribute__((fptrgroup("devmem_free_fptr_grp")))
static void release(void *ptr) { vPortFree(ptr); }
static devmem_manager_t memory = {.malloc = allocate, .free = release};

static void detect(void *arg)
{
    model_manifest_t manifest;
    int32_t *model = vpe_model_receive(&manifest);
    asr_port_t ctx = model ? asr_init(model, NULL, &memory) : NULL;
    if (ctx) mww_settings(ctx, manifest.cutoff_q16, manifest.window);
    vpe_model_finished(ctx != NULL);
    if (!ctx) {
        asr_printf("Voice PE ASR initialization failed\n");
        vTaskDelete(NULL);
        return;
    }
    unsigned expected = 0;
    for (;;) {
        audio_block_t block;
        xQueueReceive(queue, &block, portMAX_DELAY);
        int reset = block.sequence != expected;
#if VPE_ASR_BEAMFORM
        if (vpe_beamform_sync()) reset = 1;
#endif
        if (reset) {
            asr_reset(ctx);
#if VPE_ASR_BEAMFORM
            vpe_beamform_reset();
#endif
        }
#if VPE_ASR_BEAMFORM
        vpe_beamform(block.mic0, block.pcm, brick);
#endif
        expected = block.sequence + 1;
        asr_result_t result;
        if (asr_process(ctx, block.pcm, brick) != ASR_OK) {
            asr_reset(ctx);
            continue;
        }
        if (asr_get_result(ctx, &result) == ASR_OK && result.id) {
            taskENTER_CRITICAL();
            last_event = ((last_event + 0x10000u) & 0xffff0000u) |
                         ((uint32_t)result.score << 8) | result.id;
            taskEXIT_CRITICAL();
        }
    }
}

void vpe_detector_start(void)
{
#if VPE_ASR_BEAMFORM
    vpe_beamform_start();
#endif
    queue = xQueueCreate(3, sizeof(audio_block_t));
    // XTC cannot infer the recursive MicroInterpreterGraph stack bound.
    const size_t stack = configMINIMAL_STACK_SIZE + 2816;
    if (!queue) {
        vpe_model_finished(0);
        return;
    }
    if (xTaskCreate(detect, "microWakeWord", stack, NULL,
                             tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        vpe_model_finished(0);
        vQueueDelete(queue);
        queue = NULL;
    }
}

void vpe_detector_feed(const int32_t *mic0, const int32_t *mic1)
{
    if (!queue || vpe_model_state() != MODEL_READY) return;
    audio_block_t block = {.sequence = sequence++};
    for (unsigned i = 0; i < brick; ++i) {
        block.pcm[i] = mic1[i] >> 16;
#if VPE_ASR_BEAMFORM
        block.mic0[i] = mic0[i] >> 16;
#endif
    }
    xQueueSend(queue, &block, 0);
}

uint32_t vpe_detector_event(void)
{
    taskENTER_CRITICAL();
    uint32_t event = last_event;
    taskEXIT_CRITICAL();
    return event;
}
