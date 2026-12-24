#include "core/picture.h"

#ifdef HDZBOXPRO

#include <lvgl/lvgl.h>
#include <minIni.h>

#include "core/common.hh"
#include "core/osd.h"
#include "core/settings.h"
#include "driver/hardware.h"
#include "driver/screen.h"
#include "driver/tp2825.h"
#include "lang/language.h"

void picture_apply(bool is_analog) {
    screen.brightness(g_setting.image.oled);
    Set_Brightness(is_analog ? g_setting.image_analog.brightness : g_setting.image.brightness);
    Set_Saturation(is_analog ? g_setting.image_analog.saturation : g_setting.image.saturation);
    Set_Contrast(is_analog ? g_setting.image_analog.contrast : g_setting.image.contrast);
    if (is_analog)
        TP2825_Set_Filter(g_setting.image_analog.filter);
}

void change_oled_brightness(uint8_t key) {
    const int value = g_setting.image.oled + (key == DIAL_KEY_UP) - (key == DIAL_KEY_DOWN);
    if (value < MIN_SCREEN_BRIGHTNESS || value > MAX_SCREEN_BRIGHTNESS)
        return;
    g_setting.image.oled = value;
    ini_putl("image", "oled", value, SETTING_INI);
    screen.brightness(value);
    osd_message(false, "%s: %d", _lang("Panel Brightness"), value);
}

#endif
