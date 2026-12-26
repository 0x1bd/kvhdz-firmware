#include "core/fan_control.h"

#include <stdbool.h>

#include <log/log.h>
#include <minIni.h>

#include "core/common.hh"
#include "core/osd.h"
#include "core/settings.h"
#include "driver/fans.h"
#include "driver/nct75.h"
#include "lang/language.h"
#include "ui/page_common.h"

typedef enum {
    FAN_TOP = 0,
    FAN_LEFT,
    FAN_RIGHT,
    FAN_COUNT
} fans_t;

static uint16_t respeed_cnt[FAN_COUNT] = {0, 0, 0};
static uint8_t respeeding[FAN_COUNT] = {0, 0, 0};

static void set_topfan(int speed) {
    if (speed >= MIN_FAN_TOP && speed <= MAX_FAN_TOP) {
        g_setting.fans.top_speed = speed;
        fans_top_setspeed(speed);
        ini_putl("fans", "top_speed", speed, SETTING_INI);
    }
    osd_message(false, "%s: %d", _lang("Fan speed"), g_setting.fans.top_speed);
}

void step_topfan() {
    if (g_setting.fans.top_speed == MAX_FAN_TOP)
        set_topfan(MIN_FAN_TOP);
    else
        set_topfan(g_setting.fans.top_speed + 1);
}

void change_topfan(uint8_t key) {
    if (key == DIAL_KEY_UP)
        set_topfan(g_setting.fans.top_speed + 1);
    else if (key == DIAL_KEY_DOWN)
        set_topfan(g_setting.fans.top_speed - 1);
}

static uint8_t adj_speed(int which, uint8_t cur_speed, int tempe) {
    uint8_t new_speed = cur_speed;

    switch (which) {
    case FAN_TOP:
        if (tempe < 0) {
            new_speed = SAFE_FAN_TOP;
        } else if (tempe > FAN_TEMPERATURE_THR_H) {
            if (new_speed != MAX_FAN_TOP) {
                new_speed++;
                respeeding[which] = 1;
                respeed_cnt[which] = 0;
            }
        } else if (tempe < FAN_TEMPERATURE_THR_L) {
            if (new_speed != MIN_FAN_TOP) {
                new_speed--;
                respeeding[which] = 1;
                respeed_cnt[which] = 0;
            }
        }
        if (cur_speed != new_speed) {
            LOGI("Top Fan speed: %d (T=%d)", new_speed, tempe);
        }
        break;
    default:
        if (tempe > FAN_TEMPERATURE_THR_H) {
            if (new_speed != MAX_FAN_SIDE) {
                new_speed++;
                respeeding[which] = 1;
                respeed_cnt[which] = 0;
            }
        } else if (tempe < FAN_TEMPERATURE_THR_L) {
            if (new_speed != MIN_FAN_SIDE) {
                new_speed--;
                respeeding[which] = 1;
                respeed_cnt[which] = 0;
            }
        }
        if (cur_speed != new_speed) {
            LOGI("%s Fan speed: %d (T=%d)", which == FAN_LEFT ? "Left" : "Right", new_speed, tempe);
        }
        break;
    }

    return new_speed;
}

static void fans_auto_ctrl_core(int which, int tempe, bool binit) {
    static uint8_t speed[FAN_COUNT] = {2, 2, 2};
    uint8_t new_spd;

    if (binit) {
        speed[0] = speed[1] = speed[2] = 2; // Initial fan speed for auto mode
        respeed_cnt[0] = respeed_cnt[1] = respeed_cnt[2] = 0;
        respeeding[0] = respeeding[1] = respeeding[2] = 0;
        fans_top_setspeed(speed[0]);
        fans_left_setspeed(speed[1]);
        fans_right_setspeed(speed[2]);
    }

    if (respeeding[which]) {
        respeed_cnt[which]++;
        if (respeed_cnt[which] == RESPEED_WAIT_TIME) {
            respeeding[which] = false;
            respeed_cnt[which] = 0;
        }
        return;
    }

    new_spd = adj_speed(which, speed[which], tempe);
    if (new_spd != speed[which]) {
        speed[which] = new_spd;
        switch (which) {
        case FAN_TOP:
            fans_top_setspeed(speed[which]);
            break;
        case FAN_LEFT:
            fans_left_setspeed(speed[which]);
            break;
        case FAN_RIGHT:
            fans_right_setspeed(speed[which]);
            break;
        }
    }
}

static bool rescue_from_hot() {
    static fan_speed_t speed_saved;
    static bool respeeding[3] = {false, false, false};

    // Right
    if (g_temperature.right > SIDE_TEMPERATURE_RISKH) {
        if (!respeeding[0]) {
            speed_saved.right = fan_speed.right;
            respeeding[0] = true;
            fans_right_setspeed(MAX_FAN_SIDE);
            LOGI("Right fan: rescue ON.\n");
        }
    } else if (respeeding[0] && (g_temperature.right < FAN_TEMPERATURE_THR_L)) {
        fans_right_setspeed(speed_saved.right);
        respeeding[0] = false;
        LOGI("Right fan: rescue OFF.");
    }

    // Left
    if (g_temperature.left > SIDE_TEMPERATURE_RISKH) {
        if (!respeeding[1]) {
            speed_saved.left = fan_speed.left;
            respeeding[1] = true;
            fans_left_setspeed(MAX_FAN_SIDE);
            LOGI("Left fan: rescue ON.\n");
        }
    } else if (respeeding[1] && (g_temperature.left < FAN_TEMPERATURE_THR_L)) {
        fans_left_setspeed(speed_saved.left);
        respeeding[1] = false;
        LOGI("Left fan: rescue OFF.");
    }

    // Top
    if (g_temperature.top > TOP_TEMPERATURE_RISKH) {
        if (!respeeding[2]) {
            speed_saved.top = fan_speed.top;
            respeeding[2] = true;
            fans_top_setspeed(MAX_FAN_TOP);
            LOGI("Top fan: rescue ON.\n");
        }
    } else if (respeeding[2] && (g_temperature.top < TOP_TEMPERATURE_NORM)) {
        fans_top_setspeed(speed_saved.top);
        respeeding[2] = false;
        LOGI("Top fan: rescue OFF.");
    }

    g_temperature.is_rescuing = respeeding[0] || respeeding[1] || respeeding[2];
#ifdef HDZBOXPRO
    g_temperature.is_overheat = g_temperature.top > (g_temperature.is_overheat ? TOP_TEMPERATURE_RISKH - 30 : TOP_TEMPERATURE_RISKH);
#else
    g_temperature.is_overheat = (g_temperature.top > TOP_TEMPERATURE_RISKH) &&
                                (g_temperature.right > SIDE_TEMPERATURE_RISKH) &&
                                (g_temperature.left > SIDE_TEMPERATURE_RISKH);
#endif

    return g_temperature.is_rescuing;
}

void fans_auto_ctrl() {
    static uint8_t auto_mode_d;
    static fan_speed_t speed;
    uint8_t binit_r, binit_f;

    if (rescue_from_hot())
        return;

    binit_r = (auto_mode_d == 0) && (g_setting.fans.auto_mode == 1); // Manual mode -> Auto
    binit_f = (auto_mode_d == 1) && (g_setting.fans.auto_mode == 0); // Auto   mode -> manual
    auto_mode_d = g_setting.fans.auto_mode;

    if (g_setting.fans.auto_mode) {
        fans_auto_ctrl_core(FAN_TOP, g_temperature.top, binit_r);
        fans_auto_ctrl_core(FAN_RIGHT, g_temperature.right, false);
        fans_auto_ctrl_core(FAN_LEFT, g_temperature.left, false);
    } else {
        if (binit_f)
            speed.top = speed.left = speed.right = 0xFF;

        if (speed.right != g_setting.fans.right_speed) {
            fans_right_setspeed(g_setting.fans.right_speed);
            speed.right = g_setting.fans.right_speed;
        }

        if (speed.left != g_setting.fans.left_speed) {
            fans_left_setspeed(g_setting.fans.left_speed);
            speed.left = g_setting.fans.left_speed;
        }

        if (speed.top != g_setting.fans.top_speed) {
            fans_top_setspeed(g_setting.fans.top_speed);
            speed.top = g_setting.fans.top_speed;
        }
    }
}
