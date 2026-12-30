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

// The goggles can't run below this, so it's a failed read
#define MIN_VALID_MV 3000
// Failed reads in a row until they are shown, about 5 s
#define MAX_FAILED_READS 10

static bool cells_known;
static bool silenced;

// The two bytes are read separately, a single value can be far off
static int read_stable_voltage() {
    const int a = read_voltage(), b = read_voltage(), c = read_voltage();
    return LV_MAX(LV_MIN(a, b), LV_MIN(LV_MAX(a, b), c));
}

static int battery_detect_type() {
    const int mv = read_stable_voltage();
    cells_known = mv >= MIN_VALID_MV;
    // Fewest cells that can hold this voltage
    int cells = (mv + g_setting.power.calibration_offset + CELL_FULL_MV - 1) / CELL_FULL_MV;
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
        cells_known = true;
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
    static int failed = 0;
    const int mv = read_stable_voltage();
    if (mv >= MIN_VALID_MV) {
        failed = 0;
        if (!cells_known)
            battery_init();
    } else if (failed < MAX_FAILED_READS) {
        failed++;
        return;
    }
    g_battery.voltage = mv;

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

static bool beeps() {
    return g_setting.power.warning_type != SETTING_POWER_WARNING_TYPE_VISUAL && !silenced;
}

bool battery_silence() {
    if (!battery_is_low() || !beeps())
        return false;
    silenced = true;
    return true;
}

bool battery_is_silenced() {
    return silenced;
}

void battery_beep() {
    static uint32_t last_beep = 0;
    static battery_level_t last_level = BATTERY_LEVEL_OK;
    const battery_level_t level = g_battery.level;

    if (level < BATTERY_LEVEL_SOON)
        silenced = false;

    if (beeps()) {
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
