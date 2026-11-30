#include "beamform.h"
#include "vpe_weights.h"
#include <string.h>

enum { taps = sizeof(weights[0]) / sizeof(weights[0][0]) };
static int16_t history[2][taps];
static unsigned next;

void vpe_beamform_reset(void)
{
    memset(history, 0, sizeof(history));
    next = 0;
}

// The detector task owns this state. Tap zero acts on the current sample.
void vpe_beamform(const int16_t *mic0, int16_t *mic1_out, size_t samples)
{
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
