#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <lvgl/lvgl.h>

#include "core/video_files.h"
#include "ui/ui_main_menu.h"

#define ITEMS_LAYOUT_ROWS 3
#define ITEMS_LAYOUT_COLS 3
#define ITEMS_LAYOUT_CNT  (ITEMS_LAYOUT_ROWS * ITEMS_LAYOUT_COLS)

#define ITEM_GAP_W 30
#define ITEM_GAP_H 50
#define PB_X_START 0
#define PB_Y_START 0

#define ITEM_STATE_INVISIBLE 0
#define ITEM_STATE_HIGHLIGHT 1
#define ITEM_STATE_NORMAL    2

typedef struct {
    lv_obj_t *_img;
    lv_obj_t *_label;
    lv_obj_t *_arrow;
    lv_obj_t *_star;
    uint16_t x;
    uint16_t y;
    uint8_t state; // 0: invisible; 1=highlighted; 2= normal
} pb_ui_item_t;

extern page_pack_t pp_playback;

void pb_key(uint8_t key);

#ifdef __cplusplus
}
#endif
