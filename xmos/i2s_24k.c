// One callback per 24 kHz I2S frame. Keep the SDK's two-slot ring buffers
// frame-aligned while converting their contents to/from the 16 kHz pipeline.
#include <platform.h>
#include <xs1.h>
#include "rtos_i2s.h"
#include "src_low_level.h"
#include "src_rat_fir_coefs.h"
#include <limits.h>
#include <xcore/assert.h>

static int32_t restore_gain(int32_t sample, int gain)
{
    int64_t value = (int64_t)sample * gain;
    if (value > INT32_MAX) return INT32_MAX;
    if (value < INT32_MIN) return INT32_MIN;
    return (int32_t)value;
}

RTOS_I2S_APP_RECEIVE_FILTER_CALLBACK_ATTR
static size_t receive_24k(rtos_i2s_t *ctx, void *arg, int32_t *frame,
                          size_t slots, int32_t *buf, size_t available)
{
    static int32_t history[48] __attribute__((aligned(8)));
    static unsigned phase;
    xassert(slots == 2);
    if (phase == 0) {
        push_s32_48t(history, frame[0]);
        phase = 1;
        return 0;
    }
    int32_t sample = fir_s32_48t(history, src_rat_fir_ds_coefs[phase - 1], frame[0]);
    phase = phase == 1 ? 2 : 0;
    if (available < 2) return 0;
    buf[0] = restore_gain(sample, 2);
    buf[1] = 0;
    return 2;
}

RTOS_I2S_APP_SEND_FILTER_CALLBACK_ATTR
static size_t send_24k(rtos_i2s_t *ctx, void *arg, int32_t *frame,
                       size_t slots, int32_t *buf, size_t available)
{
    static int32_t history[2][32] __attribute__((aligned(8)));
    static unsigned phase;
    xassert(slots == 2);
    size_t consumed = phase != 1 && available >= 2 ? 2 : 0;
    for (unsigned ch = 0; ch < 2; ++ch) {
        int32_t sample;
        if (phase == 1) {
            sample = conv_s32_32t(history[ch], src_rat_fir_us_coefs[2]);
        } else {
            unsigned bank = phase == 0 ? 0 : 1;
            sample = fir_s32_32t(history[ch], src_rat_fir_us_coefs[bank], consumed ? buf[ch] : 0);
        }
        frame[ch] = restore_gain(sample, 3);
    }
    phase = phase == 2 ? 0 : phase + 1;
    return consumed;
}

void mww_i2s_24k_enable(rtos_i2s_t *ctx)
{
#ifndef VOICE_PE_MWW
    rtos_i2s_send_filter_cb_set(ctx, send_24k, NULL);
#endif
    rtos_i2s_receive_filter_cb_set(ctx, receive_24k, NULL);
}
