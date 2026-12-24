#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

void menu_scan_run(bool on);
void menu_scan_stop(void);          // waits until the receiver is free
float menu_scan_level(int channel); // 1.., 0 to 1, negative when not measured yet
int menu_scan_rounds(void);

#ifdef __cplusplus
}
#endif
