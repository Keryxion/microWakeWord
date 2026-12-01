#pragma once
#include <stddef.h>
#include <stdint.h>

void vpe_beamform_start(void);
int vpe_beamform_sync(void);
void vpe_beamform_reset(void);
void vpe_beamform(const int16_t *mic0, int16_t *mic1_out, size_t samples);
