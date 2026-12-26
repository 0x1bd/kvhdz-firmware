#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "ui/page_common.h"

typedef enum {
    TP2825_FILTER_NORMAL = 0,
    TP2825_FILTER_SOFT,
    TP2825_FILTER_SHARP,
    TP2825_FILTER_RANGE,
    TP2825_FILTER_STOCK, // chip defaults, no roll protection
    TP2825_FILTER_COUNT
} tp2825_filter_t;

void TP2825_Filter_Init(bool readable);
void TP2825_Set_Filter(uint8_t filter);
void TP2825_Set_Hold(bool hold, bool is_pal);
void TP2825_orbit(int orbit_setting);
void TP2825_close();
void TP2825_open();

void TP2825_init(bool is_av_in, bool is_pal);
void TP2825_Switch_Mode(bool is_pal);
void TP2825_Switch_CH(bool is_av_in);
void TP2825_Set_Clamp(int idx);

void TP2825_Set_Pclk(uint8_t inv);

#ifdef __cplusplus
}
#endif
