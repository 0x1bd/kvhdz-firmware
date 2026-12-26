#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include <lvgl/lvgl.h>

void osd_row_create(lv_obj_t *parent, bool fhd);
void osd_row_update(bool fhd);
bool osd_row_is_low(void); // in the way of a menu at the bottom

#ifdef __cplusplus
}
#endif
