#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define CELL_MIN_COUNT 2
#define CELL_MAX_COUNT 6

typedef enum {
    BATTERY_LEVEL_OK = 0,
    BATTERY_LEVEL_EARLY, // amber
    BATTERY_LEVEL_SOON,  // orange
    BATTERY_LEVEL_LOW,   // red, at or below the warning cell voltage
} battery_level_t;

typedef struct {
    int type; // cell count
    int voltage;
    int offset; // in mV
    battery_level_t level;
} sys_battery_t;

extern sys_battery_t g_battery;

void battery_init();
void battery_update();
void battery_beep();
bool battery_silence(); // false if it isn't beeping
bool battery_is_silenced();

bool battery_is_low();
int battery_get_millivolts(bool per_cell);
void battery_get_voltage_str(char *buf);
uint32_t battery_get_color(uint32_t color_ok);

#ifdef __cplusplus
}
#endif
