#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "core/settings.h"

#define HDZERO_CHANNEL_NUM (g_setting.source.hdzero_band == RACE_BAND ? 12 : 8)
#define ANALOG_CHANNEL_NUM 48

typedef enum {
    RACE_BAND = 0,
    LOW_BAND = 1,
} band_t;

void scan_channel(band_t band, uint8_t channel, uint8_t *gain_ret, bool *valid);

#ifdef __cplusplus
}
#endif
