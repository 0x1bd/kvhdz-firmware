#include "core/input_actions.h"

#include "core/app_state.h"
#include "core/common.hh"
#include "core/dvr.h"
#include "core/fan_control.h"
#include "core/ht.h"
#include "core/input_device.h"
#include "core/osd.h"
#include "core/picture.h"
#include "core/settings.h"
#include "core/sleep_mode.h"
#include "core/source.h"
#ifndef HDZBOXPRO
#include "ui/ui_image_setting.h"
#endif

static void nop() {}
static void rollerNop(uint8_t key) { (void)key; }

const action_t btnActions[] = {
    {.id = 10, .name = "None", .btnFunction = &nop},
    {.id = 0, .name = "Toggle OSD", .btnFunction = &osd_toggle},
    {.id = 1, .name = "Main menu", .btnFunction = &app_switch_to_menu},
    {.id = 2, .name = "Toggle DVR", .btnFunction = &dvr_toggle},
    {.id = 3, .name = "Center HT", .btnFunction = &ht_set_center_position},
    {.id = 4, .name = "Calibrate HT", .btnFunction = &ht_calibrate},
    {.id = 5, .name = "Go Sleep!", .btnFunction = &go_sleep},
    {.id = 6, .name = "Toggle fan speed", .btnFunction = &step_topfan},
    {.id = 7, .name = "Star DVR", .btnFunction = &dvr_star},
    {.id = 8, .name = "Toggle source", .btnFunction = &source_toggle},
    {.id = 9, .name = "Cycle source", .btnFunction = &source_cycle},
};
const size_t btnActionCount = ARRAY_SIZE(btnActions);

const action_t rollerActions[] = {
    {.id = 3, .name = "None", .rollerFunction = &rollerNop},
    {.id = 0, .name = "Switch channel", .rollerFunction = &tune_channel},
    {.id = 1, .name = "Change fan speed", .rollerFunction = &change_topfan},
    {.id = 2, .name = "Panel Brightness", .rollerFunction = &change_oled_brightness},
};
const size_t rollerActionCount = ARRAY_SIZE(rollerActions);

size_t input_action_index(const action_t *actions, size_t count, uint16_t id) {
    for (size_t i = 0; i < count; i++)
        if (actions[i].id == id)
            return i;
    return 0;
}

static void (*button(uint16_t id))() {
    return btnActions[input_action_index(btnActions, btnActionCount, id)].btnFunction;
}

void input_actions_apply() {
    roller_callback = rollerActions[input_action_index(rollerActions, rollerActionCount, g_setting.inputs.roller)].rollerFunction;
    btn_click_callback = button(g_setting.inputs.left_click);
    btn_press_callback = button(g_setting.inputs.left_press);
    rbtn_click_callback = button(g_setting.inputs.right_click);
    rbtn_press_callback = button(g_setting.inputs.right_press);
    rbtn_double_click_callback = button(g_setting.inputs.right_double_click);
}
