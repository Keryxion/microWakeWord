// Host-only generator. Run against the pinned training frontend.
#include <cstdio>
#include "tensorflow/lite/experimental/microfrontend/lib/frontend_util.h"

static void table(const char *name, int16_t *data, int count) {
    printf("static int16_t %s[] = {", name);
    for (int i = 0; i < count; ++i) {
        if (i % 12 == 0) printf("\n    ");
        printf("%d, ", data[i]);
    }
    puts("\n};");
}

int main() {
    FrontendConfig config{};
    FrontendState state{};
    FrontendFillConfigWithDefaults(&config);
    config.window.size_ms = 30;
    config.filterbank.num_channels = 40;
    config.pcan_gain_control.enable_pcan = 1;
    if (!FrontendPopulateState(&config, &state, 16000)) return 1;
    auto &f = state.filterbank;
    table("window_coeff", state.window.coefficients, 480);
    table("frequency_start", f.channel_frequency_starts, 41);
    table("weight_start", f.channel_weight_starts, 41);
    table("width", f.channel_widths, 41);
    int n = 0;
    for (int i = 0; i <= 40; ++i) {
        int end = f.channel_weight_starts[i] + f.channel_widths[i];
        if (end > n) n = end;
    }
    table("weights", f.weights, n);
    table("unweights", f.unweights, n);
    table("gain_lut", state.pcan_gain_control.gain_lut, kWideDynamicFunctionLUTSize);
    printf("enum { first_bin = %d, last_bin = %d, snr_shift = %d };\n",
           f.start_index, f.end_index, state.pcan_gain_control.snr_shift);
    FrontendFreeStateContents(&state);
}
