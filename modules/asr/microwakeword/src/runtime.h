#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
size_t mww_runtime_size(void);
void *mww_runtime_init(void *storage, uint8_t *arena, size_t bytes, const void *model);
int mww_runtime_step(void *runtime, const uint16_t *features, uint8_t *score);
int mww_runtime_reset(void *runtime);
void mww_runtime_destroy(void *runtime);
#ifdef __cplusplus
}
#endif
