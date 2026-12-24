#include "page_fans.h"

#include <stdio.h>

#include <log/log.h>
#include <minIni.h>

#include "../conf/ui.h"

#include "core/app_state.h"
#include "core/common.hh"
#include "core/osd.h"
#include "core/fan_control.h"
#include "driver/fans.h"
#include "lang/language.h"
#include "ui/page_common.h"
#include "ui/page_fans.h"
#include "ui/ui_attribute.h"
#include "ui/ui_style.h"

typedef enum {
    FANS_MODE_NO_FAN = 0,
    FANS_MODE_TOP,
    FANS_MODE_SIDE,
} fans_mode_t;

static lv_coord_t col_dsc[] = {UI_FANS_COLS};
static lv_coord_t row_dsc[] = {UI_FANS_ROWS};

static fans_mode_t fans_mode = FANS_MODE_NO_FAN;

static btn_group_t btn_group_fans;

static slider_group_t slider_group[2];

static void update_visibility() {
    slider_enable(&slider_group[0], btn_group_fans.current != 0);
    if (btn_group_fans.current == 0) {
        lv_obj_clear_flag(pp_fans.p_arr.panel[1], FLAG_SELECTABLE);
    } else {
        lv_obj_add_flag(pp_fans.p_arr.panel[1], FLAG_SELECTABLE);
    }

#if defined(HDZGOGGLE) || defined(HDZGOGGLE2)
    slider_enable(&slider_group[1], btn_group_fans.current != 0);
    if (btn_group_fans.current == 0) {
        lv_obj_clear_flag(pp_fans.p_arr.panel[2], FLAG_SELECTABLE);
    } else {
        lv_obj_add_flag(pp_fans.p_arr.panel[2], FLAG_SELECTABLE);
    }
#endif
}

static lv_obj_t *page_fans_create(lv_obj_t *parent, panel_arr_t *arr) {
    int rows = 0;
    char buf[128];
    lv_obj_t *page = lv_menu_page_create(parent, NULL);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(page, UI_PAGE_VIEW_SIZE);
    lv_obj_add_style(page, &style_subpage, LV_PART_MAIN);

    lv_obj_t *section = lv_menu_section_create(page);
    lv_obj_add_style(section, &style_submenu, LV_PART_MAIN);
    lv_obj_set_size(section, UI_PAGE_VIEW_SIZE);

    snprintf(buf, sizeof(buf), "%s:", _lang(pp_fans.name));
    create_text(NULL, section, false, buf, LV_MENU_ITEM_BUILDER_VARIANT_2);

    lv_obj_t *cont = lv_obj_create(section);
    lv_obj_set_size(cont, UI_PAGE_VIEW_SIZE);
    lv_obj_set_pos(cont, 0, 0);
    lv_obj_set_layout(cont, LV_LAYOUT_GRID);
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_style(cont, &style_context, LV_PART_MAIN);

    lv_obj_set_style_grid_column_dsc_array(cont, col_dsc, 0);
    lv_obj_set_style_grid_row_dsc_array(cont, row_dsc, 0);

    create_select_item(arr, cont);

    create_btn_group_item(&btn_group_fans, cont, 2, _lang("Auto Control"), _lang("On"), _lang("Off"), "", "", rows++);
    btn_group_set_sel(&btn_group_fans, !g_setting.fans.auto_mode);

    create_slider_item(&slider_group[0], cont, _lang("Top Fan"), MAX_FAN_TOP, 2, rows++);
    lv_slider_set_range(slider_group[0].slider, MIN_FAN_TOP, MAX_FAN_TOP);
    lv_slider_set_value(slider_group[0].slider, g_setting.fans.top_speed, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%d", g_setting.fans.top_speed);
    lv_label_set_text(slider_group[0].label, buf);

#if defined(HDZGOGGLE) || defined(HDZGOGGLE2)
    create_slider_item(&slider_group[1], cont, _lang("Side Fans"), MAX_FAN_SIDE, 2, rows++);
    lv_slider_set_range(slider_group[1].slider, MIN_FAN_SIDE, MAX_FAN_SIDE);
    lv_slider_set_value(slider_group[1].slider, g_setting.fans.left_speed, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%d", g_setting.fans.left_speed);
    lv_label_set_text(slider_group[1].label, buf);
#endif

    snprintf(buf, sizeof(buf), "< %s", _lang("Back"));
    create_label_item(cont, buf, 1, rows++, 1);
    pp_fans.p_arr.max = rows;

    update_visibility();

    return page;
}

static void fans_top_speed_inc() {
    char buf[12];
    int32_t value = lv_slider_get_value(slider_group[0].slider);

    if (value < MAX_FAN_TOP)
        value += 1;

    lv_slider_set_value(slider_group[0].slider, value, LV_ANIM_OFF);

    snprintf(buf, sizeof(buf), "%d", value);
    lv_label_set_text(slider_group[0].label, buf);

    fans_top_setspeed(value);

    g_setting.fans.top_speed = value;
    ini_putl("fans", "top_speed", value, SETTING_INI);
}

static void fans_top_speed_dec() {
    char buf[12];
    int32_t value = lv_slider_get_value(slider_group[0].slider);

    if (value > MIN_FAN_TOP)
        value -= 1;

    lv_slider_set_value(slider_group[0].slider, value, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%d", value);
    lv_label_set_text(slider_group[0].label, buf);

    fans_top_setspeed(value);

    g_setting.fans.top_speed = (uint8_t)value;
    ini_putl("fans", "top_speed", value, SETTING_INI);
}

static void fans_side_speed_inc() {
    char buf[12];
    int32_t value = lv_slider_get_value(slider_group[1].slider);

    if (value < MAX_FAN_SIDE)
        value += 1;

    lv_slider_set_value(slider_group[1].slider, value, LV_ANIM_OFF);

    snprintf(buf, sizeof(buf), "%d", value);
    lv_label_set_text(slider_group[1].label, buf);

    g_setting.fans.left_speed = value;
    ini_putl("fans", "left_speed", value, SETTING_INI);
    g_setting.fans.right_speed = value;
    ini_putl("fans", "right_speed", value, SETTING_INI);
}

static void fans_side_speed_dec() {
    char buf[12];
    int32_t value = lv_slider_get_value(slider_group[1].slider);

    if (value > MIN_FAN_SIDE)
        value -= 1;

    lv_slider_set_value(slider_group[1].slider, value, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%d", value);
    lv_label_set_text(slider_group[1].label, buf);

    g_setting.fans.left_speed = value;
    ini_putl("fans", "left_speed", value, SETTING_INI);
    g_setting.fans.right_speed = value;
    ini_putl("fans", "right_speed", value, SETTING_INI);
}

static void fans_speed_inc(void) {
    if (fans_mode == FANS_MODE_TOP) {
        fans_top_speed_inc();
    } else if (fans_mode == FANS_MODE_SIDE) {
        fans_side_speed_inc();
    }
}

static void fans_speed_dec(void) {
    if (fans_mode == FANS_MODE_TOP) {
        fans_top_speed_dec();
    } else if (fans_mode == FANS_MODE_SIDE) {
        fans_side_speed_dec();
    }
}

static void page_fans_exit_slider() {
    lv_obj_t *slider;
    if (fans_mode == FANS_MODE_TOP) {
        slider = slider_group[0].slider;
    } else if (fans_mode == FANS_MODE_SIDE) {
        slider = slider_group[1].slider;
    } else {
        return;
    }

    app_state_push(APP_STATE_SUBMENU);
    lv_obj_add_style(slider, &style_silder_main, LV_PART_MAIN);
    fans_mode = FANS_MODE_NO_FAN;
}

static void page_fans_mode_exit() {
    if (fans_mode != FANS_MODE_NO_FAN) {
        page_fans_exit_slider();
    }
}

static void page_fans_mode_on_roller(uint8_t key) {
    if (g_app_state != APP_STATE_SUBMENU_ITEM_FOCUSED) {
        return;
    }

    if (key == DIAL_KEY_UP) {
        fans_speed_dec();
    } else if (key == DIAL_KEY_DOWN) {
        fans_speed_inc();
    }
}

static void page_fans_mode_on_click(uint8_t key, int sel) {
    lv_obj_t *slider = slider_group[0].slider;

    if (sel == 0) {
        btn_group_toggle_sel(&btn_group_fans);
        g_setting.fans.auto_mode = btn_group_get_sel(&btn_group_fans) == 0;
        settings_put_bool("fans", "auto", g_setting.fans.auto_mode);
        update_visibility();
        return;
    } else if (sel == 1) {
        slider = slider_group[0].slider;
        fans_mode = FANS_MODE_TOP;
    } else if (sel == 2) {
#if defined(HDZGOGGLE) || defined(HDZGOGGLE2)
        slider = slider_group[1].slider;
        fans_mode = FANS_MODE_SIDE;
#endif
    } else {
        return;
    }

    if (g_app_state == APP_STATE_SUBMENU_ITEM_FOCUSED) {
        page_fans_exit_slider();
    } else {
        app_state_push(APP_STATE_SUBMENU_ITEM_FOCUSED);
        lv_obj_add_style(slider, &style_silder_select, LV_PART_MAIN);
    }
}

static void page_fans_enter() {
    update_slider_item_with_value(&slider_group[0], g_setting.fans.top_speed);
}

page_pack_t pp_fans = {
    .p_arr = {
        .cur = 0,
        .max = 4,
    },
    .name = "Fans",
    .create = page_fans_create,
    .enter = page_fans_enter,
    .exit = page_fans_mode_exit,
    .on_created = NULL,
    .on_update = NULL,
    .on_roller = page_fans_mode_on_roller,
    .on_click = page_fans_mode_on_click,
    .on_right_button = NULL,
};