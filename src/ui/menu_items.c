#include "ui/menu_items.h"

#ifdef HDZBOXPRO

#include <stdio.h>

#include <minIni.h>

#include "core/app_state.h"
#include "core/battery.h"
#include "core/common.hh"
#include "core/elrs.h"
#include "core/ht.h"
#include "core/osd.h"
#include "core/settings.h"
#include "core/sleep_mode.h"
#include "driver/esp32.h"
#include "driver/fans.h"
#include "driver/rtc.h"
#include "driver/screen.h"
#include "driver/tp2825.h"
#include "ui/menu_view.h"
#include "ui/page_analog_rssi.h"
#include "ui/page_clock.h"
#include "ui/page_common.h"
#include "ui/page_elrs.h"
#include "ui/page_fans.h"
#include "ui/page_focus_chart.h"
#include "ui/page_headtracker.h"
#include "ui/page_imagesettings.h"
#include "ui/page_input.h"
#include "ui/page_osd.h"
#include "ui/page_playback.h"
#include "ui/page_scannow.h"
#include "ui/page_storage.h"
#include "ui/page_version.h"
#include "ui/page_wifi.h"
#include "ui/ui_porting.h"

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))

#define FIELD(field, ini_section, ini_key)                                      \
    .value = &g_setting.field, .size = sizeof(g_setting.field),                 \
    .is_bool = __builtin_types_compatible_p(__typeof__(g_setting.field), bool), \
    .section = ini_section, .key = ini_key

#define CHOICE(label, field, section, key, ...) \
    .name = label, .type = MENU_CHOICE, FIELD(field, section, key), .options = {__VA_ARGS__}
#define SWITCH(label, field, section, key) CHOICE(label, field, section, key, "Off", "On")
#define NUMBER(label, field, section, key, lowest, highest, by) \
    .name = label, .type = MENU_NUMBER, FIELD(field, section, key), .min = lowest, .max = highest, .step = by
#define ACTION(label, function) .name = label, .type = MENU_ACTION, .run = function
#define PAGE(label, pack)       .name = label, .type = MENU_PAGE, .page = &pack
#define TOPIC(label, list)      {label, list, COUNT(list)}

static bool is_analog(void) { return g_source_info.source == SOURCE_AV_IN || g_source_info.source == SOURCE_AV_MODULE; }
static bool is_digital(void) { return !is_analog(); }
static bool has_sound(void) { return g_setting.record.audio; }
static bool has_clock_battery(void) { return rtc_has_battery() == 0; }
static bool fan_is_manual(void) { return !g_setting.fans.auto_mode; }
static bool cells_are_manual(void) { return g_setting.power.cell_count_mode == SETTING_POWER_CELL_COUNT_MODE_MANUAL; }
static bool has_esp32(void) { return g_setting.has_all_features; }

static void apply_screen(void) { screen.brightness(g_setting.image.oled); }
static void apply_fan(void) { fans_top_setspeed(g_setting.fans.top_speed); }
static void apply_orbit(void) { lvgl_screen_orbit(g_setting.osd.orbit > 0); }
static void apply_correction(void) { g_battery.offset = g_setting.power.calibration_offset; }

static void save_format(void) {
    ini_puts("record", "type", g_setting.record.format_ts ? "ts" : "mp4", REC_CONF);
}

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

static void save_elrs(void) {
    if (g_setting.elrs.enable)
        enable_esp32();
    else
        disable_esp32();
}

static void text_videos(char *buf, int len, int value) {
    if (get_videofile_cnt())
        snprintf(buf, len, "%d", get_videofile_cnt());
    else
        snprintf(buf, len, "%s", videofiles_none_found() ? "None" : "");
}
static void text_volt(char *buf, int len, int value) { snprintf(buf, len, "%.2f V", value / 1000.0); }

static void text_in_use(char *buf, int len, source_t source, const char *text) {
    snprintf(buf, len, "%s", g_source_info.source == source ? "In use" : text);
}
static void text_analog(char *buf, int len, int value) {
    text_in_use(buf, len, SOURCE_AV_MODULE, channel2str(0, 0, g_setting.source.analog_channel));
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
};

static const menu_item_t picture[] = {
    {CHOICE("Filter", image_analog.filter, "image_analog", "filter", "Normal", "Soft", "Sharp", "Range", "Stock"), .shown = is_analog},
    {NUMBER("Brightness", image_analog.brightness, "image_analog", "brightness", 0, 78, 1), .shown = is_analog},
    {NUMBER("Contrast", image_analog.contrast, "image_analog", "contrast", 0, 47, 1), .shown = is_analog},
    {NUMBER("Color", image_analog.saturation, "image_analog", "saturation", 0, 47, 1), .shown = is_analog},
    {CHOICE("Shape", source.analog_ratio, "source", "analog_ratio", "4:3", "16:9"), .shown = is_analog},
    {NUMBER("Brightness", image.brightness, "image", "brightness", 0, 78, 1), .shown = is_digital},
    {NUMBER("Contrast", image.contrast, "image", "contrast", 0, 47, 1), .shown = is_digital},
    {NUMBER("Color", image.saturation, "image", "saturation", 0, 47, 1), .shown = is_digital},
    {CHOICE("Bandwidth", source.hdzero_bw, "source", "hdzero_bw", "Wide", "Narrow"), .shown = is_digital},
    {CHOICE("Band", source.hdzero_band, "source", "hdzero_band", "Raceband", "Lowband"), .shown = is_digital, .changed = page_scannow_set_channel_label, .saved = save_band},
    {PAGE("With live video", pp_imagesettings)},
};

static const menu_item_t recording[] = {
    {CHOICE("Start", record.mode_manual, "record", "mode_manual", "Automatic", "By hand")},
    {SWITCH("With OSD", record.osd, "record", "osd")},
    {SWITCH("Sound", record.audio, "record", "audio")},
    {CHOICE("Sound from", record.audio_source, "record", "audio_source", "Mic", "Line in", "AV in"), .shown = has_sound},
    {CHOICE("Quality", record.bitrate_scale, "record", "bitrate_scale", "Normal", "1/2", "1/4")},
    {CHOICE("File type", record.format_ts, "record", "format_ts", "MP4", "TS"), .saved = save_format},
    {CHOICE("File names", record.naming, "record", "naming", "Numbers", "Date"), .shown = has_clock_battery},
};

static const menu_item_t videos[] = {
    {PAGE("Watch", pp_playback), .text = text_videos},
    {PAGE("SD card", pp_storage)},
};

static const menu_item_t goggles[] = {
    {NUMBER("Screen", image.oled, "image", "oled", 0, 12, 1), .changed = apply_screen},
    {CHOICE("Screen off", image.auto_off, "image", "auto_off", "1 min", "3 min", "5 min", "7 min", "Never")},
    {SWITCH("Automatic fan", fans.auto_mode, "fans", "auto")},
    {NUMBER("Fan", fans.top_speed, "fans", "top_speed", MIN_FAN_TOP, MAX_FAN_TOP, 1), .shown = fan_is_manual, .changed = apply_fan},
    {PAGE("Buttons", pp_input)},
    {SWITCH("Head tracker", ht.enable, "ht", "enable"), .saved = save_head_tracker},
    {PAGE("Head tracker setup", pp_headtracker)},
    {PAGE("Focus", pp_focus_chart)},
};

static const menu_item_t osd[] = {
    {CHOICE("At start", osd.startup_visibility, "osd", "startup_visibility", "Show", "Hide", "Like last time")},
    {CHOICE("Shape", osd.embedded_mode, "osd", "embedded_mode", "4:3", "16:9"), .changed = osd_update_element_positions},
    {CHOICE("Orbit", osd.orbit, "osd", "orbit", "Off", "Little", "Much"), .changed = apply_orbit},
    {CHOICE("Voltage", power.osd_display_mode, "power", "osd_display_mode", "Battery", "One cell")},
    {ACTION("Move things", page_osd_move_elements)},
};

static const menu_item_t battery[] = {
    {CHOICE("Warning", power.warning_type, "power", "warning_type", "Beep", "Message", "Both")},
    {NUMBER("Warn below", power.voltage, "power", "voltage_mv", 2800, 4200, 10), .text = text_volt},
    {CHOICE("Cells", power.cell_count_mode, "power", "cell_count_mode", "Automatic", "By hand"), .saved = save_cells},
    {NUMBER("Cell count", power.cell_count, "power", "cell_count", CELL_MIN_COUNT, CELL_MAX_COUNT, 1), .shown = cells_are_manual, .saved = save_cells},
    {NUMBER("Correction", power.calibration_offset, "power", "calibration_offset_mv", -2500, 2500, 10), .text = text_volt, .changed = apply_correction},
};

static const menu_item_t system_items[] = {
    {CHOICE("Auto scan", autoscan.status, "autoscan", "status", "On", "Last channel", "Off")},
    {CHOICE("Start with", autoscan.source, "autoscan", "source", "Last", "HDZero", "Analog", "AV in", "HDMI in")},
    {PAGE("Clock", pp_clock)},
    {SWITCH("ELRS", elrs.enable, "elrs", "enable"), .shown = has_esp32, .saved = save_elrs},
    {PAGE("ELRS setup", pp_elrs), .shown = has_esp32},
    {PAGE("WiFi", pp_wifi), .shown = has_esp32},
    {PAGE("Analog signal", pp_analog_rssi)},
    {PAGE("Firmware", pp_version)},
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

static int highest(const menu_item_t *item) {
    if (item->type == MENU_NUMBER)
        return item->max;
    int count = 0;
    while (count < MENU_MAX_OPTIONS && item->options[count])
        count++;
    return count ? count - 1 : 0;
}

static int within(const menu_item_t *item, int value) {
    if (value < lowest(item))
        return lowest(item);
    return value > highest(item) ? highest(item) : value;
}

int menu_item_get(const menu_item_t *item) {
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
    if (!item->value)
        return;
    value = within(item, value);
    if (item->is_bool)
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
    if (!item->value)
        return;
    if (item->is_bool)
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
        snprintf(buf, len, "%s", item->options[within(item, value)]);
    else if (item->type != MENU_NUMBER)
        snprintf(buf, len, "%s", "");
    else
        snprintf(buf, len, "%d", value);
}

#endif
