#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include <lvgl/lvgl.h>

#include "core/settings.h"
#include "ui/menu_view.h"

// Places of the OSD elements in a 1280x720 picture, and moving them with the dial.

typedef struct {
    int element; // osd_goggle_element_e
    int x, y, w, h;
    bool extra; // only shown for the menu, never pushes the others away. These come last
} osd_box_t;

void osd_place_all(osd_box_t *boxes, int count, float scale, int row_offset); // w and h are known

void osd_move_start(void);
bool osd_move_is_on(void);
bool osd_is_moved(int element); // not in the row
bool osd_move_is_at(int element);
void osd_move_key(menu_key_t key);
void osd_move_reset(void);

void osd_move_create_lines(lv_obj_t *parent, bool fhd);                     // below the elements
void osd_move_create_arrows(lv_obj_t *parent, bool fhd);                    // above them
void osd_move_update(const osd_box_t *boxes, int count, bool fhd, int pad); // arrows and lines

#ifdef __cplusplus
}
#endif
