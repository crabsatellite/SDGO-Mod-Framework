#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SDGO_NAMEPLATE_WIDTH_STATUS_VERSION 1u
#define SDGO_NAMEPLATE_WIDTH_STATUS_EXPORT "SdgoNameplateWidthGetStatusV1"

typedef struct SdgoNameplateWidthStatusV1 {
    uint32_t size;
    uint32_t version;
    uint32_t total_calls;
    uint32_t native_256_count;
    uint32_t widened_count;
    uint32_t billboard_scaled_count;
    uint32_t fallback_count;
    uint32_t last_measured_px;
    uint32_t last_texture_width;
    uint32_t last_billboard_width_x2;
} SdgoNameplateWidthStatusV1;

typedef int(__cdecl* SdgoNameplateWidthGetStatusV1Fn)(
    SdgoNameplateWidthStatusV1* output);

#ifdef __cplusplus
}
#endif
