#include "battery.h"

#include "core/settings.h"
#include "driver/beep.h"
#include "driver/mcp3021.h"
#include "ui/page_common.h"
#include <stdio.h>

sys_battery_t g_battery;

// Full LiHV cell, a standard cell is full at 4200
#define CELL_FULL_MV 4350

// Cell voltage between two warning levels
#define LEVEL_STEP_MV 75
// A level is only left once the voltage recovers by this much
#define LEVEL_HYSTERESIS_MV 30

static int battery_detect_type() {
    // Fewest cells that can hold this voltage
    int cells = (read_voltage() + CELL_FULL_MV - 1) / CELL_FULL_MV;
    if (cells < CELL_MIN_COUNT)
        return CELL_MIN_COUNT;
    if (cells > CELL_MAX_COUNT)
        return CELL_MAX_COUNT;
    return cells;
}

void battery_init() {
    switch (g_setting.power.cell_count_mode) {
    default:
    case SETTING_POWER_CELL_COUNT_MODE_AUTO:
        g_battery.type = battery_detect_type();
        g_setting.power.cell_count = g_battery.type;
        break;
    case SETTING_POWER_CELL_COUNT_MODE_MANUAL:
        g_battery.type = g_setting.power.cell_count;
        break;
    }
}

static battery_level_t battery_level_at(int cell_volt) {
    const int low = g_setting.power.voltage;
    if (cell_volt <= low)
        return BATTERY_LEVEL_LOW;
    if (cell_volt <= low + LEVEL_STEP_MV)
        return BATTERY_LEVEL_SOON;
    if (cell_volt <= low + 2 * LEVEL_STEP_MV)
        return BATTERY_LEVEL_EARLY;
    return BATTERY_LEVEL_OK;
}

void battery_update() {
    g_battery.voltage = read_voltage();

    if (g_battery.type == 0) {
        g_battery.level = BATTERY_LEVEL_LOW;
        return;
    }

    const int cell_volt = battery_get_millivolts(true);
    battery_level_t level = battery_level_at(cell_volt);
    if (level < g_battery.level) {
        // recovering, don't flicker between two levels
        level = battery_level_at(cell_volt - LEVEL_HYSTERESIS_MV);
        if (level > g_battery.level)
            level = g_battery.level;
    }
    g_battery.level = level;
}

bool battery_is_low() {
    return g_battery.level == BATTERY_LEVEL_LOW;
}

uint32_t battery_get_color(uint32_t color_ok) {
    switch (g_battery.level) {
    case BATTERY_LEVEL_EARLY:
        return 0xFFD000;
    case BATTERY_LEVEL_SOON:
        return 0xFF8000;
    case BATTERY_LEVEL_LOW:
        return 0xFF0000;
    default:
        return color_ok;
    }
}

int battery_get_millivolts(bool per_cell) {
    if (per_cell && g_battery.type > 0) {
        return (g_battery.voltage + g_battery.offset) / g_battery.type;
    }
    return g_battery.voltage + g_battery.offset;
}

void battery_get_voltage_str(char *buf) {
    switch (g_setting.power.osd_display_mode) {

    default:
    case SETTING_POWER_OSD_DISPLAY_MODE_TOTAL: {
        int bat_mv = battery_get_millivolts(false);
        sprintf(buf, "%dS %d.%02dV",
                g_battery.type,
                bat_mv / 1000,
                bat_mv % 1000 / 10);
        break;
    }

    case SETTING_POWER_OSD_DISPLAY_MODE_CELL: {
        int bat_mv = battery_get_millivolts(true);
        sprintf(buf, "%dS %d.%02dV/C",
                g_battery.type,
                bat_mv / 1000,
                bat_mv % 1000 / 10);
        break;
    }
    }
}

void battery_beep() {
    static uint32_t last_beep = 0;
    static battery_level_t last_level = BATTERY_LEVEL_OK;
    const battery_level_t level = g_battery.level;

    if (g_setting.power.warning_type != SETTING_POWER_WARNING_TYPE_VISUAL) {
        if (level == BATTERY_LEVEL_LOW) {
            if (lv_tick_elaps(last_beep) >= 500) {
                last_beep = lv_tick_get();
                beep();
            }
        } else if (level == BATTERY_LEVEL_SOON && last_level < BATTERY_LEVEL_SOON) {
            beep(); // single heads up before the battery is low
        }
    }
    last_level = level;
}
