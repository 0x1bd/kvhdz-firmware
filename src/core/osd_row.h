#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include <lvgl/lvgl.h>

void osd_row_create(lv_obj_t *parent, bool fhd);
void osd_row_update(bool fhd);
int osd_row_count(int y, int h); // elements in these rows

#ifdef __cplusplus
}
#endif
