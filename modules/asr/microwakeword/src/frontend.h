#pragma once

#include "tensorflow/lite/experimental/microfrontend/lib/frontend.h"

// Mutable frontend buffers belong to an individual ASR instance.
struct mww_frontend {
    struct FrontendState state;
    int16_t samples[480], windowed[480];
    int32_t fft[514] __attribute__((aligned(8)));
    struct complex_int16_t spectrum[257] __attribute__((aligned(8)));
    uint64_t work[41];
    uint32_t estimate[40];
};

void mww_frontend_init(struct mww_frontend *f);
