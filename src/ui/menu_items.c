#include "ui/menu_items.h"

#include <stdio.h>

#include <minIni.h>

#include "core/app_state.h"
#include "core/battery.h"
#include "core/common.hh"
#include "core/elrs.h"
#include "core/fan_control.h"
#include "core/ht.h"
#include "core/osd.h"
#include "core/osd_move.h"
#include "core/scan.h"
#include "core/settings.h"
#include "core/sleep_mode.h"
#include "core/source.h"
#include "core/video_files.h"
#include "driver/esp32.h"
#include "driver/fans.h"
#include "driver/hardware.h"
#include "driver/rtc.h"
#include "driver/screen.h"
#include "driver/tp2825.h"
#include "ui/menu_actions.h"
#include "ui/menu_colors.h"
#include "ui/menu_draw.h"
#include "ui/menu_screen.h"
#include "ui/menu_view.h"
#include "ui/page_common.h"
#include "ui/ui_porting.h"

#define LENGTH(list) (sizeof(list) / sizeof((list)[0]))
#define COUNT(list)  ((int)(LENGTH(list) + 0 * sizeof(char[LENGTH(list) <= MENU_LIST_MAX ? 1 : -1]))) // does not build if the list is too long

#define FIELD(field, ini_section, ini_key)                                      \
    .value = &g_setting.field, .size = sizeof(g_setting.field),                 \
    .is_bool = __builtin_types_compatible_p(__typeof__(g_setting.field), bool), \
    .section = ini_section, .key = ini_key

#define CHOICE(label, field, section, key, ...) \
    .name = label, .type = MENU_CHOICE, FIELD(field, section, key), .options = (const char *const[]) { __VA_ARGS__, NULL }
#define SWITCH(label, field, section, key) CHOICE(label, field, section, key, "Off", "On")
#define SHOWN(label, element_name, name_in_file) SWITCH(label, osd.element[OSD_GOGGLE_##element_name].show, "osd", "element_" name_in_file "_show")
#define NUMBER(label, field, section, key, lowest, highest, by) \
    .name = label, .type = MENU_NUMBER, FIELD(field, section, key), .min = lowest, .max = highest, .step = by
#define ACTION(label, function) .name = label, .type = MENU_ACTION, .run = function
#define INFO(label, function)   .name = label, .type = MENU_ACTION, .text = function
#define LIST(label, list)       .name = label, .type = MENU_LIST, .items = list, .count = COUNT(list)
#define LIVE(label, a_state)    .name = label, .type = MENU_LIVE, .state = a_state
#define BUTTON(label, which) \
    .name = label, .type = MENU_CHOICE, .options = button_names, .get = get_##which, .set = set_##which, .saved = save_buttons
#define CLOCK(label, field, lowest, highest) \
    .name = label, .type = MENU_NUMBER, .min = lowest, .max = highest, .step = 1, .get = get_##field, .set = set_##field, .saved = save_clock
#define TOPIC(label, list) {label, list, COUNT(list)}

static bool is_analog(void) { return g_source_info.source == SOURCE_AV_IN || g_source_info.source == SOURCE_AV_MODULE; }
static bool is_digital(void) { return !is_analog(); }
static bool has_sound(void) { return g_setting.record.audio; }
static bool has_clock_battery(void) { return rtc_has_battery() == 0; }
static bool fan_is_manual(void) { return !g_setting.fans.auto_mode; }
static bool cells_are_manual(void) { return g_setting.power.cell_count_mode == SETTING_POWER_CELL_COUNT_MODE_MANUAL; }
#ifdef HDZGOGGLE
static bool has_filters(void) { return false; }
#else
static bool has_filters(void) { return is_analog(); }
#endif
#ifdef HDZBOXPRO
static bool has_side_fans(void) { return false; }
static bool has_menu_rate(void) { return true; }
static bool has_module_power(void) { return false; }
#else
static bool has_side_fans(void) { return fan_is_manual(); }
static bool has_menu_rate(void) { return false; }
static bool has_module_power(void) { return getHwRevision() >= HW_REV_2; }
#endif
#ifdef HDZGOGGLE2
static bool has_two_receivers(void) { return true; }
#else
static bool has_two_receivers(void) { return false; }
#endif
static bool has_tracker(void) { return g_setting.osd.element[OSD_GOGGLE_TRACKER].show; }
static bool has_esp32(void) { return g_setting.has_all_features; }
static bool elrs_is_on(void) { return g_setting.elrs.enable; }
static bool can_send_channel(void) { return elrs_is_on() && (g_source_info.source == SOURCE_HDZERO || (g_source_info.source == SOURCE_AV_MODULE && source_has_tuner())); }
static bool has_live_video(void) { return !menu_is_live() && g_source_info.source != SOURCE_HDMI_IN; }
static bool analog_menu(void) { return is_analog() && !menu_is_live(); }
static bool digital_menu(void) { return is_digital() && !menu_is_live(); }

static void apply_menu_color(void) { draw_accent = menu_colors[g_setting.menu.color]; }
static void apply_screen(void) { screen.brightness(g_setting.image.oled); }
static void apply_fan(void) { fans_top_setspeed(g_setting.fans.top_speed); }
static void apply_side_fans(void) { g_setting.fans.right_speed = g_setting.fans.left_speed; }
static void save_side_fans(void) { ini_putl("fans", "right_speed", g_setting.fans.right_speed, SETTING_INI); }
static void save_module_power(void) { ini_putl("power", "external_analog_power_auto", g_setting.power.external_analog_power_auto, SETTING_INI); }
static void apply_orbit(void) { lvgl_screen_orbit(g_setting.osd.orbit > 0); }
static void apply_max_angle(void) { ht_set_maxangle(g_setting.ht.max_angle); }
static void apply_filter(void) {
    if (menu_is_live())
        TP2825_Set_Filter(g_setting.image_analog.filter);
}
static void apply_brightness(void) {
    if (menu_is_live())
        Set_Brightness(is_analog() ? g_setting.image_analog.brightness : g_setting.image.brightness);
}
static void apply_contrast(void) {
    if (menu_is_live())
        Set_Contrast(is_analog() ? g_setting.image_analog.contrast : g_setting.image.contrast);
}
static void apply_color(void) {
    if (menu_is_live())
        Set_Saturation(is_analog() ? g_setting.image_analog.saturation : g_setting.image.saturation);
}
static void apply_correction(void) { g_battery.offset = g_setting.power.calibration_offset; }

static void save_format(void) {
    ini_puts("record", "type", g_setting.record.format_ts ? "ts" : "mp4", REC_CONF);
    if (g_setting.record.format_ts && g_setting.record.osd_file) {
        g_setting.record.osd = true;
        g_setting.record.osd_file = false;
        save_record_osd();
    }
}
static int usable_record_osd(void) { return g_setting.record.format_ts ? 2 : 4; }

static void save_cells(void) { // counts the cells again if that is automatic
    battery_init();
    ini_putl("power", "cell_count", g_battery.type, SETTING_INI);
}

static void save_head_tracker(void) {
    if (g_setting.ht.enable)
        ht_enable();
    else
        ht_disable();
}

static void save_menu_rate(void) {
    if (g_hw_stat.source_mode == SOURCE_MODE_UI && g_hw_stat.vdpo_tmg != (g_setting.menu.slow ? VDPO_TMG_720P60 : VDPO_TMG_720P90))
        Display_UI();
}

static void save_elrs(void) {
    if (g_setting.elrs.enable)
        enable_esp32();
    else
        disable_esp32();
}

static void text_volt(char *buf, int len, int value) { snprintf(buf, len, "%.2f V", value / 1000.0); }

static void text_in_use(char *buf, int len, source_t source, const char *text) {
    snprintf(buf, len, "%s", g_source_info.source == source ? "In use" : text);
}
static void text_analog(char *buf, int len, int value) {
    text_in_use(buf, len, SOURCE_AV_MODULE, source_has_tuner() ? channel2str(0, 0, g_setting.source.analog_channel) : g_source_info.av_bay_status ? "Signal" : "No signal");
}
static void text_hdzero(char *buf, int len, int value) {
    text_in_use(buf, len, SOURCE_HDZERO, channel2str(1, g_setting.source.hdzero_band, g_setting.scan.channel & 0x7F));
}
static void text_av_in(char *buf, int len, int value) {
    text_in_use(buf, len, SOURCE_AV_IN, g_source_info.av_in_status ? "Signal" : "No signal");
}
static void text_hdmi(char *buf, int len, int value) {
    text_in_use(buf, len, SOURCE_HDMI_IN, g_source_info.hdmi_in_status ? "Signal" : "No signal");
}

static void use_analog(void) {
    g_source_info.source = SOURCE_AV_MODULE;
    menu_show_channels();
    if (!source_has_tuner())
        menu_fly();
}
static void use_hdzero(void) {
    g_source_info.source = SOURCE_HDZERO;
    menu_show_channels();
}
static void use_av_in(void) {
    g_source_info.source = SOURCE_AV_IN;
    menu_show_channels();
    menu_fly();
}
static void use_hdmi(void) {
    if (!g_source_info.hdmi_in_status)
        return;
    g_source_info.source = SOURCE_HDMI_IN;
    menu_show_channels();
    menu_fly();
}

static void save_band(void) {
    if ((g_setting.scan.channel & 0x7F) <= HDZERO_CHANNEL_NUM)
        return;
    g_setting.scan.channel = 1;
    ini_putl("scan", "channel", g_setting.scan.channel, SETTING_INI);
}

static const menu_item_t source[] = {
    {ACTION("Analog", use_analog), .text = text_analog},
    {ACTION("HDZero", use_hdzero), .text = text_hdzero},
    {ACTION("HDMI in", use_hdmi), .text = text_hdmi},
    {ACTION("AV in", use_av_in), .text = text_av_in},
    {CHOICE("Analog from", source.analog_module, "source", "analog_module", "Built-in", "Module"), .shown = has_two_receivers},
    {CHOICE("Module power", power.external_analog_power_auto, "power", "external_analog_power_auto", "Always", "When used"), .shown = has_module_power, .saved = save_module_power},
};

static const menu_item_t picture[] = {
    {LIVE("Adjust live", APP_STATE_IMS), .lines = 3, .shown = has_live_video},
    {NUMBER("Screen", image.oled, "image", "oled", MIN_SCREEN_BRIGHTNESS, MAX_SCREEN_BRIGHTNESS, 1), .shown = menu_is_live, .changed = apply_screen},
    {CHOICE("Filter", image_analog.filter, "image_analog", "filter", "Normal", "Soft", "Sharp", "Range", "Stock"), .shown = has_filters, .changed = apply_filter},
    {NUMBER("Brightness", image_analog.brightness, "image_analog", "brightness", 0, 78, 1), .shown = is_analog, .changed = apply_brightness},
    {NUMBER("Contrast", image_analog.contrast, "image_analog", "contrast", 0, 47, 1), .shown = is_analog, .changed = apply_contrast},
    {NUMBER("Saturation", image_analog.saturation, "image_analog", "saturation", 0, 47, 1), .shown = is_analog, .changed = apply_color},
    {CHOICE("Aspect ratio", source.analog_ratio, "source", "analog_ratio", "4:3", "16:9"), .shown = analog_menu},
    {NUMBER("Brightness", image.brightness, "image", "brightness", 0, 78, 1), .shown = is_digital, .changed = apply_brightness},
    {NUMBER("Contrast", image.contrast, "image", "contrast", 0, 47, 1), .shown = is_digital, .changed = apply_contrast},
    {NUMBER("Saturation", image.saturation, "image", "saturation", 0, 47, 1), .shown = is_digital, .changed = apply_color},
    {CHOICE("Bandwidth", source.hdzero_bw, "source", "hdzero_bw", "Wide", "Narrow"), .shown = digital_menu},
    {CHOICE("Band", source.hdzero_band, "source", "hdzero_band", "Raceband", "Lowband"), .shown = digital_menu, .saved = save_band},
    {ACTION("Reset picture", reset_picture), .confirm = true},
};

static const menu_item_t recording[] = {
    {CHOICE("Start", record.mode_manual, "record", "mode_manual", "Automatic", "Manual")},
    {.name = "OSD", .type = MENU_CHOICE, .options = (const char *const[]){"Off", "In video", "Separate", "Both", NULL}, .usable = usable_record_osd, .needs = "needs MP4", .get = get_record_osd, .set = set_record_osd, .saved = save_record_osd},
    {SWITCH("Sound", record.audio, "record", "audio")},
    {CHOICE("Sound from", record.audio_source, "record", "audio_source", "Mic", "Line in", "AV in"), .shown = has_sound},
    {CHOICE("Quality", record.bitrate_scale, "record", "bitrate_scale", "Normal", "1/2", "1/4")},
    {CHOICE("File type", record.format_ts, "record", "format_ts", "MP4", "TS"), .saved = save_format},
    {CHOICE("File names", record.naming, "record", "naming", "Numbers", "Date"), .shown = has_clock_battery},
    {CHOICE("When full", record.replace_oldest, "record", "replace_oldest", "Stop", "Replace oldest")},
};

static const menu_item_t sd_card[] = {
    {INFO("Free", text_free)},
    {ACTION("Delete videos", delete_videos), .confirm = true, .shown = card_is_mounted},
    {ACTION("Repair", repair_card), .confirm = true, .shown = card_is_mounted},
    {ACTION("Format", format_card), .confirm = true, .shown = card_is_inserted},
    {SWITCH("Write log", storage.logging, "storage", "logging"), .saved = save_logging},
};

static const menu_item_t videos[] = {
    {ACTION("Watch", menu_open_videos), .text = text_videos},
    {LIST("SD card", sd_card), .text = text_free},
};

static const menu_item_t buttons[] = {
    {.name = "Dial", .type = MENU_CHOICE, .options = dial_names, .get = get_roller, .set = set_roller, .saved = save_buttons},
    {BUTTON("Press", left_click)},
    {BUTTON("Hold", left_press)},
    {BUTTON("Right press", right_click)},
    {BUTTON("Right hold", right_press)},
    {BUTTON("Right double", right_double_click)},
    {CHOICE("Hold in menu", menu.hold_goes_back, "menu", "hold_goes_back", "Fly", "Back")},
};

static const menu_item_t head_tracker[] = {
    {SWITCH("Tracking", ht.enable, "ht", "enable"), .saved = save_head_tracker},
    {ACTION("Center", ht_set_center_position), .text = text_position},
    {ACTION("Calibrate", calibrate_head_tracker)},
    {ACTION("Drone is here", set_tracker_home), .text = text_tracker_home, .shown = has_tracker},
    {NUMBER("Range", ht.max_angle, "ht", "max_angle", 1, 360, 1), .changed = apply_max_angle},
    {CHOICE("Tilt alarm", ht.alarm_state, "ht", "alarm_state", "Off", "With video", "When armed")},
    {ACTION("Alarm angle", ht_set_alarm_angle), .text = text_alarm_angle},
};

static const menu_item_t customization[] = {
    {ACTION("Name", type_name), .text = text_name},
    {CHOICE("OSD color", osd.color, "osd", "color", OSD_COLOR_NAMES), .sample = osd_colors},
    {CHOICE("Menu color", menu.color, "menu", "color", MENU_COLOR_NAMES), .changed = apply_menu_color},
    {CHOICE("Opening", menu.opening, "menu", "opening", "Classic", "Split", "Bar")},
};

static const menu_item_t goggles[] = {
    {NUMBER("Screen", image.oled, "image", "oled", MIN_SCREEN_BRIGHTNESS, MAX_SCREEN_BRIGHTNESS, 1), .changed = apply_screen},
    {CHOICE("Screen off", image.auto_off, "image", "auto_off", "1 min", "3 min", "5 min", "7 min", "Never")},
    {CHOICE("Menu rate", menu.slow, "menu", "slow", "90 Hz", "60 Hz"), .shown = has_menu_rate, .saved = save_menu_rate},
    {SWITCH("Automatic fan", fans.auto_mode, "fans", "auto")},
    {NUMBER("Fan", fans.top_speed, "fans", "top_speed", MIN_FAN_TOP, MAX_FAN_TOP, 1), .shown = fan_is_manual, .changed = apply_fan},
    {NUMBER("Side fans", fans.left_speed, "fans", "left_speed", MIN_FAN_SIDE, MAX_FAN_SIDE, 1), .shown = has_side_fans, .changed = apply_side_fans, .saved = save_side_fans},
    {LIST("Buttons", buttons)},
    {LIST("Head tracker", head_tracker), .text = text_head_tracker},
    {ACTION("Focus", menu_open_focus)},
    {LIST("Customization", customization)},
};

static const menu_item_t info[] = {
    {ACTION("Move", osd_move_start)},
    {SHOWN("Channel", CHANNEL, "channel")},
    {SHOWN("Voltage", BATTERY_VOLTAGE, "battery_voltage")},
    {SHOWN("Recording", SD_REC, "sd_rec")},
    {SHOWN("Time left", TIME_LEFT, "time_left")},
    {SHOWN("Signal", VLQ, "vlq")},
    {SHOWN("Antennas", ANT0, "ant0"), .get = get_antennas, .set = set_antennas, .saved = save_antennas},
    {SHOWN("Antenna tracker", TRACKER, "tracker")},
    {SHOWN("VTX temp", VTX_TEMP, "vtx_temp")},
    {SHOWN("Latency lock", LATENCY_LOCK, "latency_lock")},
    {SHOWN("Fan", TOPFAN_SPEED, "topfan_speed")},
    {SHOWN("Time", CLOCK_TIME, "clock_time")},
    {SHOWN("Date", CLOCK_DATE, "clock_date")},
    {SHOWN("Low battery", BATTERY_LOW, "battery_low")},
    {SHOWN("Goggle temp", VRX_TEMP, "vrx_temp")},
    {CHOICE("Signal style", osd.signal_bar, "osd", "signal_bar", "Steps", "Bar")},
    {SWITCH("Signal colors", osd.signal_colors, "osd", "signal_colors")},
    {CHOICE("Size", osd.size, "osd", "size", "Small", "Normal", "Large")},
    {ACTION("Reset all", reset_row), .confirm = true},
};

static const menu_item_t osd[] = {
    {CHOICE("At start", osd.startup_visibility, "osd", "startup_visibility", "Show", "Hide", "Last")},
    {CHOICE("Aspect ratio", osd.embedded_mode, "osd", "embedded_mode", "4:3", "16:9")},
    {CHOICE("Orbit", osd.orbit, "osd", "orbit", "Off", "Low", "High"), .changed = apply_orbit},
    {CHOICE("Voltage", power.osd_display_mode, "power", "osd_display_mode", "Battery", "One cell")},
    {LIVE("Goggle OSD", APP_STATE_OSD_ELEMENT_PREV), .items = info, .count = COUNT(info), .shown = has_live_video, .lines = 6},
};

static const menu_item_t battery[] = {
    {CHOICE("Warning", power.warning_type, "power", "warning_type", "Beep", "Message", "Both")},
    {NUMBER("Warn below", power.voltage, "power", "voltage_mv", 2800, 4200, 10), .text = text_volt},
    {CHOICE("Cells", power.cell_count_mode, "power", "cell_count_mode", "Automatic", "Manual"), .saved = save_cells},
    {NUMBER("Cell count", power.cell_count, "power", "cell_count", CELL_MIN_COUNT, CELL_MAX_COUNT, 1), .shown = cells_are_manual, .saved = save_cells},
    {NUMBER("Voltage offset", power.calibration_offset, "power", "calibration_offset_mv", -2500, 2500, 10), .text = text_volt, .changed = apply_correction},
};

static const menu_item_t clock_items[] = {
    {CLOCK("Hour", hour, 0, 23), .text = text_hour},
    {CLOCK("Minute", min, 0, 59), .text = text_minute},
    {CLOCK("Day", day, 1, 31)},
    {CLOCK("Month", month, 1, 12), .text = text_month},
    {CLOCK("Year", year, 2024, 2099)},
    {CHOICE("Format", clock.format, "clock", "format", "12 hours", "24 hours")},
};

static const menu_item_t signal_meter[] = {
    {ACTION("Drone off", measure_silence), .text = text_silence},
    {ACTION("Drone on", measure_signal), .text = text_signal},
};

static const menu_item_t firmware[] = {
    {INFO("Installed", text_version)},
    {.name = "Update", .type = MENU_CHOICE, .choices = firmware_files, .get = get_firmware, .set = set_firmware, .saved = install_firmware, .text = text_update},
    {ACTION("Reset settings", reset_settings), .confirm = true},
};

static const menu_item_t elrs[] = {
    {SWITCH("Backpack", elrs.enable, "elrs", "enable"), .saved = save_elrs},
    {ACTION("Bind", bind_elrs), .shown = elrs_is_on},
    {ACTION("Send channel", send_channel), .text = text_channel, .shown = can_send_channel},
    {ACTION("Start Wi-Fi", start_elrs_wifi), .shown = elrs_is_on},
};

static const menu_item_t system_items[] = {
    {CHOICE("At start", autoscan.status, "autoscan", "status", "Scan", "Live video", "Menu")},
    {CHOICE("Start with", autoscan.source, "autoscan", "source", "Last", "HDZero", "Analog", "AV in", "HDMI in")},
    {SWITCH("Remember place", menu.remember_place, "menu", "remember_place")},
    {LIST("Clock", clock_items), .text = text_clock},
    {LIST("ELRS", elrs), .shown = has_esp32, .text = text_elrs},
    {LIST("Signal meter", signal_meter), .shown = source_has_tuner},
    {LIST("Firmware", firmware)},
    {ACTION("Sleep", go_sleep)},
};

const menu_topic_t menu_topics[] = {
    TOPIC("Source", source),
    TOPIC("Picture", picture),
    TOPIC("Recording", recording),
    TOPIC("Videos", videos),
    TOPIC("Goggles", goggles),
    TOPIC("OSD", osd),
    TOPIC("Battery", battery),
    TOPIC("System", system_items),
};
const int menu_topic_count = COUNT(menu_topics);

bool menu_item_shown(const menu_item_t *item) {
    return !item->shown || item->shown();
}

static int lowest(const menu_item_t *item) {
    return item->type == MENU_NUMBER ? item->min : 0;
}

const char *const *menu_item_options(const menu_item_t *item) {
    static const char *const no_yes[] = {"No", "Yes", NULL};
    return item->confirm ? no_yes : item->choices ? item->choices()
                                                  : item->options;
}

static int highest(const menu_item_t *item) {
    if (item->type == MENU_NUMBER)
        return item->max;
    if (item->usable)
        return item->usable() - 1;
    const char *const *options = menu_item_options(item);
    int count = 0;
    while (options && options[count])
        count++;
    return count ? count - 1 : 0;
}

static int within(const menu_item_t *item, int value) {
    if (value < lowest(item))
        return lowest(item);
    return value > highest(item) ? highest(item) : value;
}

static int answer = 0; // to an action with .confirm

int menu_item_get(const menu_item_t *item) {
    if (item->confirm)
        return answer;
    if (item->get)
        return item->get();
    if (!item->value)
        return 0;
    if (item->is_bool)
        return *(bool *)item->value;
    switch (item->size) {
    case 1:
        return *(uint8_t *)item->value;
    case 2:
        return *(uint16_t *)item->value;
    default:
        return *(int32_t *)item->value;
    }
}

void menu_item_set(const menu_item_t *item, int value) {
    value = within(item, value);
    if (item->confirm)
        answer = value;
    else if (item->set)
        item->set(value);
    else if (!item->value)
        return;
    else if (item->is_bool)
        *(bool *)item->value = value;
    else if (item->size == 1)
        *(uint8_t *)item->value = value;
    else if (item->size == 2)
        *(uint16_t *)item->value = value;
    else
        *(int32_t *)item->value = value;

    if (item->changed)
        item->changed();
}

void menu_item_save(const menu_item_t *item) {
    if (item->confirm) {
        const bool yes = answer;
        answer = 0;
        if (yes)
            item->run();
        return;
    }
    if (!item->value)
        ;
    else if (item->is_bool)
        ini_puts(item->section, item->key, menu_item_get(item) ? "true" : "false", SETTING_INI);
    else
        ini_putl(item->section, item->key, menu_item_get(item), SETTING_INI);

    if (item->saved)
        item->saved();
}

int menu_item_turn(const menu_item_t *item, int steps) {
    return within(item, menu_item_get(item) + steps * (item->type == MENU_NUMBER ? item->step : 1));
}

void menu_item_text(const menu_item_t *item, int value, char *buf, int len) {
    if (item->text)
        item->text(buf, len, value);
    else if (item->type == MENU_CHOICE)
        snprintf(buf, len, "%s", menu_item_options(item)[within(item, value)]);
    else if (item->type != MENU_NUMBER)
        snprintf(buf, len, "%s", "");
    else
        snprintf(buf, len, "%d", value);
}
