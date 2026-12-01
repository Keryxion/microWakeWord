#include "model_upload.h"
#include "platform/platform_conf.h"
#include "platform/driver_instances.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static uint8_t storage[MODEL_CAPACITY] __attribute__((aligned(8)));
static uint8_t state = MODEL_WAITING;

uint8_t vpe_model_state(void)
{
    taskENTER_CRITICAL();
    uint8_t result = state;
    taskEXIT_CRITICAL();
    return result;
}

void vpe_model_finished(int success)
{
    taskENTER_CRITICAL();
    state = success ? MODEL_READY : MODEL_REJECTED;
    taskEXIT_CRITICAL();
}

// Only tile 0's validated boot upload uses this intertile port.
int32_t *vpe_model_receive(model_manifest_t *manifest)
{
    taskENTER_CRITICAL();
    state = MODEL_IDLE;
    taskEXIT_CRITICAL();
    size_t len = rtos_intertile_rx_len(intertile_ctx, MODEL_PORT, portMAX_DELAY);
    xassert(len == sizeof(*manifest));
    rtos_intertile_rx_data(intertile_ctx, manifest, len);
    xassert(manifest->size <= sizeof(storage));
    uint32_t offset = 0, crc = UINT32_MAX;
    while (offset < manifest->size) {
        len = rtos_intertile_rx_len(intertile_ctx, MODEL_PORT, portMAX_DELAY);
        xassert(len && len <= MODEL_CHUNK && len <= manifest->size - offset);
        rtos_intertile_rx_data(intertile_ctx, storage + offset, len);
        for (size_t i = 0; i < len; ++i) {
            crc ^= storage[offset + i];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1u));
        }
        offset += len;
    }
    uint32_t root = upload_u32(storage);
    if (~crc != manifest->crc || memcmp(storage + 4, "TFL3", 4) ||
        root < 8 || root > manifest->size - 4 || (root & 3)) return NULL;
    return (int32_t *)storage;
}
