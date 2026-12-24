#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "core/scan.h"
#include "ui/ui_main_menu.h"
#include <lvgl/lvgl.h>

int scan(void);
int scan_reinit(void);
void autoscan_exit(void);
bool scan_click(void);
void page_scannow_set_channel_label(void);

extern page_pack_t pp_scannow;

#ifdef __cplusplus
}
#endif
