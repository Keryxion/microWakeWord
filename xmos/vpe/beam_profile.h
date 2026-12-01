#pragma once
#include <stdint.h>

// I2C and intertile wire format: count, then 32 little-endian Q15 taps per mic.
enum { vpe_max_taps = 32, vpe_profile_bytes = 129, vpe_profile_port = 9 };
typedef struct { uint8_t bytes[vpe_profile_bytes]; } vpe_profile_t;
