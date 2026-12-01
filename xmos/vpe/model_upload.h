#pragma once
#include <stddef.h>
#include <stdint.h>

enum { MODEL_CAPACITY = 65536, MODEL_PORT = 17, MODEL_CHUNK = 192 };
enum { MODEL_IDLE, MODEL_RECEIVING, MODEL_STARTING, MODEL_READY, MODEL_REJECTED, MODEL_WAITING };
enum { MODEL_STATUS = 0x52, MODEL_BEGIN = 0x53, MODEL_DATA = 0x54 };
typedef struct { uint32_t size, crc, cutoff_q16, window; } model_manifest_t;

static inline uint32_t upload_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int32_t *vpe_model_receive(model_manifest_t *);
void vpe_model_finished(int success);
uint8_t vpe_model_state(void);
