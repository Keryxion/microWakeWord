#include "beamform.h"
#include "beam_profile.h"
#include "platform/platform_conf.h"
#include "platform/driver_instances.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static unsigned taps;
static int16_t weights[2][vpe_max_taps];
static int16_t history[2][vpe_max_taps];
static vpe_profile_t pending;
static unsigned revision;
static unsigned applied;

static void receive_profiles(void *arg)
{
    for (;;) {
        vpe_profile_t message;
        size_t len = rtos_intertile_rx_len(intertile_ctx, vpe_profile_port, portMAX_DELAY);
        xassert(len == sizeof(message));
        rtos_intertile_rx_data(intertile_ctx, &message, len);
        taskENTER_CRITICAL();
        if (memcmp(&pending, &message, sizeof(message)) != 0) {
            pending = message;
            ++revision;
        }
        taskEXIT_CRITICAL();
    }
}

void vpe_beamform_start(void)
{
    BaseType_t created = xTaskCreate(receive_profiles, "FIR config",
            configMINIMAL_STACK_SIZE + RTOS_THREAD_STACK_SIZE(receive_profiles),
            NULL, tskIDLE_PRIORITY + 2, NULL);
    configASSERT(created == pdPASS);
}

int vpe_beamform_sync(void)
{
    vpe_profile_t message;
    taskENTER_CRITICAL();
    int changed = applied != revision;
    if (changed) {
        message = pending;
        applied = revision;
    }
    taskEXIT_CRITICAL();
    if (!changed) return 0;
    taps = message.bytes[0];
    for (unsigned ch = 0; ch < 2; ++ch) {
        for (unsigned k = 0; k < taps; ++k) {
            unsigned offset = 1 + 2 * (ch * vpe_max_taps + k);
            weights[ch][k] = (int16_t)(message.bytes[offset] | message.bytes[offset + 1] << 8);
        }
    }
    vpe_beamform_reset();
    return 1;
}
static unsigned next;

void vpe_beamform_reset(void)
{
    memset(history, 0, sizeof(history));
    next = 0;
}

// The detector task owns this state. Tap zero acts on the current sample.
void vpe_beamform(const int16_t *mic0, int16_t *mic1_out, size_t samples)
{
    if (!taps) return;
    for (size_t i = 0; i < samples; ++i) {
        history[0][next] = mic0[i];
        history[1][next] = mic1_out[i];
        int64_t sum = 0;
        unsigned pos = next;
        for (unsigned k = 0; k < taps; ++k) {
            sum += (int32_t)weights[0][k] * history[0][pos];
            sum += (int32_t)weights[1][k] * history[1][pos];
            pos = pos ? pos - 1 : taps - 1;
        }
        int64_t pcm = (sum + 16384) >> 15;
        if (pcm > INT16_MAX) pcm = INT16_MAX;
        if (pcm < INT16_MIN) pcm = INT16_MIN;
        mic1_out[i] = (int16_t)pcm;
        next = next + 1 == taps ? 0 : next + 1;
    }
}
