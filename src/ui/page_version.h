#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <lvgl/lvgl.h>

#include "ui/ui_main_menu.h"

extern page_pack_t pp_version;

void version_update(int sel);
void process_bar_update(const int value0, const int value1);
void bar_update(int sel, int value);
void version_update_title();

void *thread_version(void *ptr);

#ifdef __cplusplus
}
#endif
