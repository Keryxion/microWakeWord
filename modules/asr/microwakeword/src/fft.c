#include "xmath/xmath.h"
#include "tensorflow/lite/experimental/microfrontend/lib/fft.h"
#include <string.h>

void FftReset(struct FftState *state)
{
    memset(state->scratch, 0, state->scratch_size);
    memset(state->output, 0, (state->fft_size / 2 + 1) * sizeof(*state->output));
}

void FftCompute(struct FftState *state, const int16_t *samples, int input_shift)
{
    int32_t *data = state->scratch;
    for (unsigned i = 0; i < state->input_size; ++i) data[i] = samples[i];
    memset(data + state->input_size, 0, (state->fft_size - state->input_size) * sizeof(*data));
    bfp_s32_t time;
    bfp_s32_init(&time, data, input_shift, state->fft_size, 1);
    bfp_complex_s32_t *bins = bfp_fft_forward_mono(&time);
    bfp_fft_unpack_mono(bins);
    // The training frontend's fixed-point transform divides each bin by 512.
    // Keep eight fractional bits until conversion to the frontend int16 format.
    bfp_complex_s32_use_exponent(bins, 1);
    for (unsigned i = 0; i < bins->length; ++i) {
        state->output[i].real = (bins->data[i].re + 128) >> 8;
        state->output[i].imag = (bins->data[i].im + 128) >> 8;
    }
}
