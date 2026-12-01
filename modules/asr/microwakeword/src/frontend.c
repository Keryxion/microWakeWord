#include "frontend.h"
#include "tables.inc"

void mww_frontend_init(struct mww_frontend *f)
{
    f->state.window = (struct WindowState){480, window_coeff, 160, f->samples, 0, f->windowed, 0};
    f->state.fft = (struct FftState){NULL, f->spectrum, 512, 480, f->fft, sizeof(f->fft)};
    f->state.filterbank = (struct FilterbankState){40, first_bin, last_bin, frequency_start,
        weight_start, width, weights, unweights, f->work};
    f->state.noise_reduction = (struct NoiseReductionState){10, 409, 983, 819, 40, f->estimate};
    f->state.pcan_gain_control = (struct PcanGainControlState){1, f->estimate, 40, gain_lut, snr_shift};
    f->state.log_scale = (struct LogScaleState){1, 6};
    FrontendReset(&f->state);
}
