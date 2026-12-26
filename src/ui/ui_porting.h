#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "../conf/ui.h"
#include <stdbool.h>
#include <stdint.h>

#define DISP_OVERSCAN    8
#define DISP_HOR_RES_HD  1280
#define DISP_VER_RES_HD  720
#define DRAW_HOR_RES_HD  (DISP_HOR_RES_HD + DISP_OVERSCAN)
#define DRAW_VER_RES_HD  (DISP_VER_RES_HD + DISP_OVERSCAN)
#define DRAW_HOR_RES_FHD (DISP_HOR_RES_FHD + DISP_OVERSCAN)
#define DRAW_VER_RES_FHD (DISP_VER_RES_FHD + DISP_OVERSCAN)

int lvgl_init_porting();
int lvgl_switch_to_720p();
int lvgl_switch_to_1080p();
void lvgl_screen_orbit(bool enable);

#ifdef HDZBOXPRO
#define UI_REFRESH_MS 11.103
#else
#define UI_REFRESH_MS 20.0
#endif

// Tiles of 32x24. The menu draws to a hidden buffer, which is shown at the next refresh.
void ui_changed(int x, int y, int w, int h);
void ui_flush(const uint32_t *buf, int y1, int y2);
void ui_flush_row(const uint32_t *row, int y);
void ui_flush_rows_end(void);
void ui_flip_start(void);
void ui_flip_finish(void); // waits until everything is on the screen
bool ui_flip_pace(void);   // waits until the next frame can be drawn, false if none is on its way
void ui_fill(uint32_t color, int y1, int y2);
void ui_keep_rows(int y1, int y2);
bool ui_is_scaled(void);    // the menu is drawn at 1280x720, a 1080p screen gets it 1.5 times as large
void ui_screen_clear(void); // before the resolution changes, the picture would be garbled until the next one

// 1.5 times as large, a side of n pixels becomes n + n / 2
void ui_scale(uint32_t *to, int to_stride, const uint32_t *from, int from_stride, int w, int h);

#ifdef __cplusplus
}
#endif
