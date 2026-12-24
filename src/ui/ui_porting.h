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

#define UI_REFRESH_MS 11.103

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

#ifdef __cplusplus
}
#endif
