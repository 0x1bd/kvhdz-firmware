#include "ui/ui_image_setting.h"

#include <stdio.h>

#include <log/log.h>
#include <lvgl/lvgl.h>
#include <minIni.h>

#include "../conf/ui.h"
#include "core/common.hh"
#include "core/osd.h"
#include "driver/hardware.h"
#include "driver/screen.h"
#include "driver/tp2825.h"
#include "lang/language.h"
#include "ui/page_common.h"
#include "ui/page_imagesettings.h"

///////////////////////////////////////////////////////////////////////////////
// locals
static lv_obj_t *canvas_ims;
static uint8_t canvas_buf[LV_CANVAS_BUF_SIZE_TRUE_COLOR(IMS_CANVAS_WIDTH, IMS_CANVAS_HEIGHT)];
static lv_draw_line_dsc_t line_dsc;
static lv_draw_label_dsc_t label_dsc;
static ims_page_t ims_page;
static uint8_t ims_state;
// global
bool g_bShowIMS = false;

///////////////////////////////////////////////////////////////////////////////
//
static bool ims_is_analog = false;

static bool ims_has_filter() {
#if defined(HDZBOXPRO)
    return ims_is_analog;
#else
    return false;
#endif
}

static bool ims_item_is_listed(uint8_t index) {
    return index != IMS_FILTER || ims_has_filter();
}

static void ims_item_init(uint8_t index, int row, const char *title, int max, int value) {
    ims_slider_t *item = &ims_page.items[index];

    item->x = 30;
    item->y = 15 + 25 * row;
    item->type = max > 0;
    snprintf(item->title, sizeof(item->title), "%s", title);
    item->range[0] = 0;
    item->range[1] = max;
    item->value = value;
    item->state = index == IMS_PANEL;
}

static void ims_page_init() {
    char buf[64];
    uint8_t brightness, saturation, contrast;
    const int last_row = ims_has_filter() ? 6 : 5;

    ims_get_video(&brightness, &saturation, &contrast);

    snprintf(buf, sizeof(buf), "%s:", _lang("Panel"));
    ims_item_init(IMS_PANEL, 0, buf, 12, g_setting.image.oled);
    snprintf(buf, sizeof(buf), "%s:", _lang("Brightness"));
    ims_item_init(IMS_BRIGHTNESS, 1, buf, 78, brightness);
    snprintf(buf, sizeof(buf), "%s:", _lang("Saturation"));
    ims_item_init(IMS_SATURATION, 2, buf, 47, saturation);
    snprintf(buf, sizeof(buf), "%s:", _lang("Contrast"));
    ims_item_init(IMS_CONTRAST, 3, buf, 47, contrast);
    snprintf(buf, sizeof(buf), "Panel %s:", _lang("Auto Off"));
    ims_item_init(IMS_AUTO_OFF, 4, buf, 4, g_setting.image.auto_off);
    snprintf(buf, sizeof(buf), "%s:", _lang("Filter"));
    ims_item_init(IMS_FILTER, 5, buf, TP2825_FILTER_COUNT - 1, g_setting.image_analog.filter);
    snprintf(buf, sizeof(buf), "< %s", _lang("Back"));
    ims_item_init(IMS_BACK, last_row, buf, 0, 0);
    ims_item_init(IMS_RESET, last_row, _lang("Reset All"), 0, 0);
    ims_page.items[IMS_RESET].x += 200;

    ims_page.selection = IMS_PANEL;
}

static void ims_apply_video() {
    uint8_t brightness, saturation, contrast;

    ims_get_video(&brightness, &saturation, &contrast);
    Set_Brightness(brightness);
    Set_Saturation(saturation);
    Set_Contrast(contrast);
    if (ims_has_filter())
        TP2825_Set_Filter(g_setting.image_analog.filter);
}

// brightness, saturation and contrast of the source that is shown
void ims_get_video(uint8_t *brightness, uint8_t *saturation, uint8_t *contrast) {
    if (ims_is_analog) {
        *brightness = g_setting.image_analog.brightness;
        *saturation = g_setting.image_analog.saturation;
        *contrast = g_setting.image_analog.contrast;
    } else {
        *brightness = g_setting.image.brightness;
        *saturation = g_setting.image.saturation;
        *contrast = g_setting.image.contrast;
    }
}

void ims_apply_source(bool is_analog) {
    ims_is_analog = is_analog;
    ims_state = 0;
    ims_page_init();
    screen.brightness(g_setting.image.oled);
    ims_apply_video();
    set_slider_value();
}

static void show_ims_slider(uint8_t index) {
    ims_slider_t *p_slider = &ims_page.items[index];

    char buf[32];
    lv_point_t points[2];

    if (p_slider->state == 0) { // 0=not selected, 1=selected, 2=slider bar selected
        label_dsc.color = DARK_GRAY;
        line_dsc.color = DARK_GRAY;
    } else if (p_slider->state == 1) {
        label_dsc.color = LIGHT_WHITE;
        line_dsc.color = LIGHT_WHITE;
    } else {
        label_dsc.color = LIGHT_WHITE;
        line_dsc.color = LIGHT_GREEN;
    }

    lv_canvas_draw_text(canvas_ims, p_slider->x, p_slider->y, 200, &label_dsc, p_slider->title);
    if (p_slider->type == 0) {
        return;
    }

    switch (index) {
    case IMS_AUTO_OFF: {
        if (p_slider->value == 4)
            snprintf(buf, sizeof(buf), "%s", _lang("Never"));
        else
            snprintf(buf, sizeof(buf), "%d %s", (p_slider->value << 1) + 1, _lang("min"));
        break;
    }

    case IMS_FILTER: {
        static const char *names[TP2825_FILTER_COUNT] = {"Normal", "Soft", "Sharp", "Range", "Stock"};
        snprintf(buf, sizeof(buf), "%s", names[p_slider->value]);
        break;
    }

    default:
        snprintf(buf, sizeof(buf), "%d", p_slider->value);
        break;
    }

    lv_canvas_draw_text(canvas_ims, 340 + p_slider->x, p_slider->y, 200, &label_dsc, buf);

    line_dsc.width = 3;
    points[0].x = SLIDER_XSTART;
    points[1].x = SLIDER_XEND;
    points[0].y = points[1].y = p_slider->y + 6;
    lv_canvas_draw_line(canvas_ims, points, 2, &line_dsc);

    line_dsc.width = 12;
    points[0].y = points[1].y = p_slider->y + 6;
    points[0].x = SLIDER_XSTART + p_slider->value * (SLIDER_XEND - SLIDER_XSTART - SLIDER_WIDTH) / (p_slider->range[1] - p_slider->range[0]);
    points[1].x = points[0].x + SLIDER_WIDTH;
    lv_canvas_draw_line(canvas_ims, points, 2, &line_dsc);
}

void ims_update() {
    if (!g_bShowIMS) {
        lv_obj_add_flag(canvas_ims, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    // Clear background
    lv_obj_clear_flag(canvas_ims, LV_OBJ_FLAG_HIDDEN);
    lv_canvas_fill_bg(canvas_ims, DARK, LV_OPA_COVER);

    // Draw each items
    for (uint8_t i = 0; i < IMS_ITEM_COUNT; i++) {
        if (ims_item_is_listed(i))
            show_ims_slider(i);
    }
}

void ims_init(void) {
    canvas_ims = lv_canvas_create(lv_scr_act());
    lv_obj_clear_flag(canvas_ims, LV_OBJ_FLAG_SCROLLABLE);

    lv_canvas_set_buffer(canvas_ims, canvas_buf, IMS_CANVAS_WIDTH, IMS_CANVAS_HEIGHT, LV_IMG_CF_TRUE_COLOR);
    lv_obj_align(canvas_ims, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(canvas_ims, LV_OBJ_FLAG_HIDDEN);
    lv_draw_line_dsc_init(&line_dsc);
    lv_draw_label_dsc_init(&label_dsc);
    label_dsc.font = UI_MENU_LABEL_FONT;
    g_bShowIMS = false;

    ims_apply_source(false);
}

void ims_save() {
    const uint8_t brightness = ims_page.items[IMS_BRIGHTNESS].value;
    const uint8_t saturation = ims_page.items[IMS_SATURATION].value;
    const uint8_t contrast = ims_page.items[IMS_CONTRAST].value;
    const char *section = ims_is_analog ? "image_analog" : "image";

    if (ims_is_analog) {
        g_setting.image_analog.brightness = brightness;
        g_setting.image_analog.saturation = saturation;
        g_setting.image_analog.contrast = contrast;
    } else {
        g_setting.image.brightness = brightness;
        g_setting.image.saturation = saturation;
        g_setting.image.contrast = contrast;
    }
    ini_putl(section, "brightness", brightness, SETTING_INI);
    ini_putl(section, "saturation", saturation, SETTING_INI);
    ini_putl(section, "contrast", contrast, SETTING_INI);

    if (ims_has_filter()) {
        g_setting.image_analog.filter = ims_page.items[IMS_FILTER].value;
        ini_putl("image_analog", "filter", g_setting.image_analog.filter, SETTING_INI);
    }
    ims_apply_video();

    g_setting.image.oled = ims_page.items[IMS_PANEL].value;
    ini_putl("image", "oled", g_setting.image.oled, SETTING_INI);
    screen.brightness(g_setting.image.oled);

    g_setting.image.auto_off = ims_page.items[IMS_AUTO_OFF].value;
    ini_putl("image", "auto_off", g_setting.image.auto_off, SETTING_INI);

    osd_update_element_positions();
}

void change_oled_brightness(uint8_t key) {
    if (key == DIAL_KEY_UP) {
        if (g_setting.image.oled != MAX_SCREEN_BRIGHTNESS) {
            g_setting.image.oled += 1;
        } else {
            return;
        }
    } else if (key == DIAL_KEY_DOWN) {
        if (g_setting.image.oled != MIN_SCREEN_BRIGHTNESS) {
            g_setting.image.oled -= 1;
        } else {
            return;
        }
    }

    ini_putl("image", "oled", g_setting.image.oled, SETTING_INI);
    screen.brightness(g_setting.image.oled);
    osd_message(false, "%s: %d", _lang("Panel Brightness"), g_setting.image.oled);
}

///////////////////////////////////////////////////////////////////////////////
// key:
//   1 = dial up
//   2 = dial down
//   3 = click
// return
//   1 = ims done
//   0 = ongoing
uint8_t ims_key(uint8_t key) {
    int16_t value;
    uint8_t ret = 0;
    LOGI("ims_key key: %d state: %d selection: %d", key, ims_state, ims_page.selection);

    if (ims_state == 0) {
        ims_state = 1;
    }

    if (ims_state == 1) { // select between items
        g_bShowIMS = true;

        switch (key) {
        case DIAL_KEY_UP:
            ims_page.items[ims_page.selection].state = 0;
            do {
                ims_page.selection = (ims_page.selection + 1) % IMS_ITEM_COUNT;
            } while (!ims_item_is_listed(ims_page.selection));
            ims_page.items[ims_page.selection].state = 1;
            break;

        case DIAL_KEY_DOWN:
            ims_page.items[ims_page.selection].state = 0;
            do {
                ims_page.selection = (ims_page.selection + IMS_ITEM_COUNT - 1) % IMS_ITEM_COUNT;
            } while (!ims_item_is_listed(ims_page.selection));
            ims_page.items[ims_page.selection].state = 1;
            break;

        case DIAL_KEY_CLICK:
            if (ims_page.selection == IMS_BACK) {
                ims_state = 0;
                g_bShowIMS = false;
                ims_save();
                ret = 1;
            } else if (ims_page.selection == IMS_RESET) {
                ims_page.items[IMS_PANEL].value = g_setting_defaults.image.oled;
                ims_page.items[IMS_BRIGHTNESS].value = g_setting_defaults.image.brightness;
                ims_page.items[IMS_SATURATION].value = g_setting_defaults.image.saturation;
                ims_page.items[IMS_CONTRAST].value = g_setting_defaults.image.contrast;
                ims_page.items[IMS_AUTO_OFF].value = g_setting_defaults.image.auto_off;
                ims_page.items[IMS_FILTER].value = TP2825_FILTER_NORMAL;
                ims_save();
            } else {
                ims_page.items[ims_page.selection].state = 2;
                ims_state = 2;
            }
            break;

        default:
            LOGE("ims_key unhandled key %d", key);
            ims_state = 0;
            break;
        }
    } else if (ims_state == 2) { // tune up/down values
        g_bShowIMS = true;
        value = 0;

        switch (key) {
        case DIAL_KEY_DOWN:
            value = ims_page.items[ims_page.selection].value;
            if (value != ims_page.items[ims_page.selection].range[1]) {
                value++;
                ims_page.items[ims_page.selection].value = value;
            }
            break;

        case DIAL_KEY_UP:
            value = ims_page.items[ims_page.selection].value;
            if (value != ims_page.items[ims_page.selection].range[0]) {
                value--;
                ims_page.items[ims_page.selection].value = value;
            }
            break;

        case DIAL_KEY_CLICK:
            value = ims_page.items[ims_page.selection].value;
            ims_page.items[ims_page.selection].state = 1;
            ims_state = 1;
            break;

        default:
            break;
        }

        switch (ims_page.selection) {
        case IMS_PANEL:
            screen.brightness(value);
            break;

        case IMS_BRIGHTNESS:
            Set_Brightness(value);
            break;

        case IMS_SATURATION:
            Set_Saturation(value);
            break;

        case IMS_CONTRAST:
            Set_Contrast(value);
            break;

        case IMS_AUTO_OFF:
            g_setting.image.auto_off = ims_page.items[IMS_AUTO_OFF].value;
            ini_putl("image", "auto_off", g_setting.image.auto_off, SETTING_INI);
            break;

        case IMS_FILTER:
            TP2825_Set_Filter(value);
            break;

        default:
            LOGE("ims_key unhandled selection %d", ims_page.selection);
            ims_state = 0;
            g_bShowIMS = false;
            break;
        }
    }
    return ret;
}
