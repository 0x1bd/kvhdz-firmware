#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include "record/battery_flight.h"

// Voltage and current from the OSD text that a drone sends over HDZero
void battery_text_update(void);
bool battery_text_is_running(int ms); // for so long already
bool battery_text_take(battery_use_t *use); // once after each flight

#ifdef __cplusplus
}
#endif
