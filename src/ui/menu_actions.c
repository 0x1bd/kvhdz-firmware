#include "ui/menu_actions.h"

#ifdef HDZBOXPRO

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <log/log.h>
#include <minIni.h>

#include "core/common.hh"
#include "core/firmware.h"
#include "core/ht.h"
#include "core/input_actions.h"
#include "core/osd.h"
#include "core/picture.h"
#include "core/sdcard_tools.h"
#include "core/settings.h"
#include "core/video_files.h"
#include "driver/beep.h"
#include "driver/rtc.h"
#include "driver/rtc6715.h"
#include "ui/menu_screen.h"
#include "ui/page_common.h"
#include "util/sdcard.h"
#include "util/system.h"

static const menu_result_t nothing = {0};

void reset_picture(void) {
    const bool analog = g_source_info.source == SOURCE_AV_IN || g_source_info.source == SOURCE_AV_MODULE;
    if (analog) {
        g_setting.image_analog = g_setting_defaults.image_analog;
        ini_putl("image_analog", "filter", g_setting.image_analog.filter, SETTING_INI);
        ini_putl("image_analog", "brightness", g_setting.image_analog.brightness, SETTING_INI);
        ini_putl("image_analog", "contrast", g_setting.image_analog.contrast, SETTING_INI);
        ini_putl("image_analog", "saturation", g_setting.image_analog.saturation, SETTING_INI);
    } else {
        g_setting.image.brightness = g_setting_defaults.image.brightness;
        g_setting.image.contrast = g_setting_defaults.image.contrast;
        g_setting.image.saturation = g_setting_defaults.image.saturation;
        ini_putl("image", "brightness", g_setting.image.brightness, SETTING_INI);
        ini_putl("image", "contrast", g_setting.image.contrast, SETTING_INI);
        ini_putl("image", "saturation", g_setting.image.saturation, SETTING_INI);
    }
    if (menu_is_live())
        picture_apply(analog);
}

bool card_is_mounted(void) {
    return g_sdcard_enable && !sdcard_is_repairing() && !sdcard_is_locked();
}

bool card_is_inserted(void) {
    return sdcard_inserted() && !sdcard_is_repairing() && !sdcard_is_locked();
}

static menu_result_t do_delete_videos(void) {
    system_exec("rm -rf " MEDIA_FILES_DIR "*");
    walk_sdcard();
    g_sdcard_det_req = 1;
    return nothing;
}

void delete_videos(void) {
    menu_work(&(menu_work_t){"Deleting", "All videos on the SD card", do_delete_videos});
}

static menu_result_t do_repair(void) {
    const repair_codes_t code = sdcard_repair();
    g_sdcard_det_req = 1;
    if (code == RPC_SUCCESS_NO_CHANGES)
        return (menu_result_t){"The card is fine", "Nothing had to be repaired"};
    if (code == RPC_SUCCESS_CARD_FIXED)
        return (menu_result_t){"Repaired", "The SD card works again"};
    LOGE("sd repair failed: %d", code);
    return (menu_result_t){"Not repaired", "Formatting the card may help"};
}

void repair_card(void) {
    menu_work(&(menu_work_t){"Repairing", "Leave the SD card in and the power on", do_repair});
}

static menu_result_t do_format(void) {
    const format_codes_t code = sdcard_format();
    clear_videofile_cnt();
    g_sdcard_det_req = 1;
    if (code == FMC_SUCCESS)
        return (menu_result_t){"Formatted", "The SD card is empty"};
    LOGE("sd format failed: %d", code);
    return (menu_result_t){"Not formatted", "Please try another SD card"};
}

void format_card(void) {
    menu_work(&(menu_work_t){"Formatting", "Leave the SD card in and the power on", do_format});
}

void save_logging(void) {
    if (!g_setting.storage.logging) {
        if (log_file_opened())
            log_file_close();
    } else if (!log_file_opened()) {
        log_file_open(APP_LOG_FILE);
    }
}

void text_free(char *buf, int len, int value) {
    if (g_sdcard_enable)
        snprintf(buf, len, "%.1f GB free", sdcard_free_size() / 1024.0);
    else
        snprintf(buf, len, "No card");
}

void text_videos(char *buf, int len, int value) {
    if (get_videofile_cnt())
        snprintf(buf, len, "%d", get_videofile_cnt());
    else
        snprintf(buf, len, "%s", videofiles_none_found() ? "None" : "");
}

// The names are in the order of the lists in input_actions.c

const char *const dial_names[] = {"Nothing", "Channel", "Fan", "Screen", NULL};
const char *const button_names[] = {"Nothing", "OSD on, off", "Menu", "Record", "Center head", "Calibrate head", "Sleep", "Fan", "Star", "HDZero, analog", "Next source", NULL};

int get_roller(void) {
    return input_action_index(rollerActions, rollerActionCount, g_setting.inputs.roller);
}
void set_roller(int i) {
    g_setting.inputs.roller = rollerActions[i].id;
}

#define BUTTON(name)                                                                  \
    int get_##name(void) {                                                            \
        return input_action_index(btnActions, btnActionCount, g_setting.inputs.name); \
    }                                                                                 \
    void set_##name(int i) {                                                          \
        g_setting.inputs.name = btnActions[i].id;                                     \
    }

BUTTON(left_click)
BUTTON(left_press)
BUTTON(right_click)
BUTTON(right_press)
BUTTON(right_double_click)

void save_buttons(void) {
    const setting_inputs_t *in = &g_setting.inputs;
    ini_putl("inputs", "roller", in->roller, SETTING_INI);
    ini_putl("inputs", "left_click", in->left_click, SETTING_INI);
    ini_putl("inputs", "left_press", in->left_press, SETTING_INI);
    ini_putl("inputs", "right_click", in->right_click, SETTING_INI);
    ini_putl("inputs", "right_press", in->right_press, SETTING_INI);
    ini_putl("inputs", "right_double_click", in->right_double_click, SETTING_INI);
    input_actions_apply();
}

static menu_result_t do_calibrate(void) {
    if (!ht_try_calibrate())
        return (menu_result_t){"Not calibrated", "The motion sensor does not answer"};
    return (menu_result_t){"Calibrated", "The head tracker is ready"};
}

void calibrate_head_tracker(void) {
    menu_work(&(menu_work_t){"Calibrating", "Put the goggles down and don't move them", do_calibrate});
}

void text_head_tracker(char *buf, int len, int value) {
    snprintf(buf, len, "%s", g_setting.ht.enable ? "On" : "Off");
}

void text_position(char *buf, int len, int value) {
    const int16_t *c = ht_get_channels();
    if (g_setting.ht.enable)
        snprintf(buf, len, "%d  %d  %d", c[0], c[1], c[2]);
    else
        snprintf(buf, len, "Off");
}

void text_alarm_angle(char *buf, int len, int value) {
    snprintf(buf, len, "%d", g_setting.ht.alarm_angle);
}

// In the order of osd_goggle_element_e

const char *const thing_names[] = {"Fan", "Latency", "VTX heat", "Goggle heat", "Low battery", "Voltage", "Date", "Time", "Channel",
                                   "Recording", "Link quality", "Antenna 1", "Antenna 2", "Antenna 3", "Antenna 4", NULL};
static char *const thing_keys[OSD_GOGGLE_NUM] = {"topfan_speed", "latency_lock", "vtx_temp", "vrx_temp", "battery_low", "battery_voltage",
                                                 "clock_date", "clock_time", "channel", "sd_rec", "vlq", "ant0", "ant1", "ant2", "ant3",
                                                 "goggle_temp_top", "goggle_temp_left", "goggle_temp_right"};
static int thing = 0;

#define PLACE(axis) (*(g_setting.osd.embedded_mode == EMBEDDED_16x9 ? &g_setting.osd.element[thing].position.mode_16_9.axis \
                                                                    : &g_setting.osd.element[thing].position.mode_4_3.axis))

int get_thing(void) { return thing; }
void set_thing(int i) { thing = i; }
int get_thing_shown(void) { return g_setting.osd.element[thing].show; }
void set_thing_shown(int on) { g_setting.osd.element[thing].show = on; }
int get_thing_x(void) { return PLACE(x); }
int get_thing_y(void) { return PLACE(y); }

void set_thing_x(int x) {
    PLACE(x) = x;
    osd_update_element_positions();
}

void set_thing_y(int y) {
    PLACE(y) = y;
    osd_update_element_positions();
}

void save_thing(void) {
    settings_put_osd_element(&g_setting.osd.element[thing], thing_keys[thing]);
}

void reset_things(void) {
    memcpy(g_setting.osd.element, g_setting_defaults.osd.element, sizeof(g_setting.osd.element));
    for (int i = 0; i < OSD_GOGGLE_NUM; i++)
        settings_put_osd_element(&g_setting.osd.element[i], thing_keys[i]);
    osd_update_element_positions();
}

bool thing_is_low(void) {
    static bool low = false;
    const int y = PLACE(y);
    low = y > (low ? 280 : 440);
    return low;
}

static struct rtc_date draft, loaded;
static uint32_t loaded_at;

static struct rtc_date *date(void) {
    if (!menu_is_editing()) {
        rtc_get_clock(&draft);
        loaded = draft;
        loaded_at = lv_tick_get();
    }
    return &draft;
}

#define FIELD(name)                               \
    int get_##name(void) { return date()->name; } \
    void set_##name(int v) { draft.name = v; }

FIELD(hour)
FIELD(min)
FIELD(day)
FIELD(month)
FIELD(year)

void save_clock(void) {
    struct rtc_date d = draft;
    struct timeval tv;

    d.day = LV_MIN(d.day, rtc_days_per_month(d.year, d.month - 1));
    if (draft.min != loaded.min) {
        d.sec = 0;
    } else {
        rtc_rd2tv(&d, &tv);
        tv.tv_sec += lv_tick_elaps(loaded_at) / 1000;
        rtc_tv2rd(&tv, &d);
    }
    rtc_set_clock(&d);

    g_setting.clock.year = d.year, g_setting.clock.month = d.month, g_setting.clock.day = d.day;
    g_setting.clock.hour = d.hour, g_setting.clock.min = d.min, g_setting.clock.sec = d.sec;
    ini_putl("clock", "year", d.year, SETTING_INI);
    ini_putl("clock", "month", d.month, SETTING_INI);
    ini_putl("clock", "day", d.day, SETTING_INI);
    ini_putl("clock", "hour", d.hour, SETTING_INI);
    ini_putl("clock", "min", d.min, SETTING_INI);
    ini_putl("clock", "sec", d.sec, SETTING_INI);
}

void text_hour(char *buf, int len, int hour) {
    if (g_setting.clock.format)
        snprintf(buf, len, "%02d", hour);
    else
        snprintf(buf, len, "%d %s", (hour + 11) % 12 + 1, hour < 12 ? "AM" : "PM");
}

void text_minute(char *buf, int len, int min) {
    snprintf(buf, len, "%02d", min);
}

void text_month(char *buf, int len, int month) {
    static const char *const names[] = {"January", "February", "March", "April", "May", "June", "July",
                                        "August", "September", "October", "November", "December"};
    snprintf(buf, len, "%s", names[LV_CLAMP(1, month, 12) - 1]);
}

void text_clock(char *buf, int len, int value) {
    const struct rtc_date *d = date();
    if (g_setting.clock.format)
        snprintf(buf, len, "%d:%02d", d->hour, d->min);
    else
        snprintf(buf, len, "%d:%02d %s", (d->hour + 11) % 12 + 1, d->min, d->hour < 12 ? "AM" : "PM");
}

static int measure(void) {
    int sum = 0;
    rtc6715.init(1, 0);
    rtc6715.set_ch(32); // R1
    sleep(1);
    for (int i = 0; i < 16; i++) {
        sum += rtc6715_get_rssi();
        usleep(20000);
    }
    rtc6715.init(0, 0);
    return sum / 16;
}

static menu_result_t do_measure_silence(void) {
    g_setting.analog_rssi.calib_min = measure();
    ini_putl("analog_rssi", "calib_min", g_setting.analog_rssi.calib_min, SETTING_INI);
    return nothing;
}

static menu_result_t do_measure_signal(void) {
    g_setting.analog_rssi.calib_max = measure();
    ini_putl("analog_rssi", "calib_max", g_setting.analog_rssi.calib_max, SETTING_INI);
    return nothing;
}

void measure_silence(void) {
    menu_work(&(menu_work_t){"Measuring", "R1 without a drone", do_measure_silence});
}

void measure_signal(void) {
    menu_work(&(menu_work_t){"Measuring", "R1 with your drone close by", do_measure_signal});
}

void text_silence(char *buf, int len, int value) {
    snprintf(buf, len, "%.2f V", g_setting.analog_rssi.calib_min / 1000.0);
}

void text_signal(char *buf, int len, int value) {
    snprintf(buf, len, "%.2f V", g_setting.analog_rssi.calib_max / 1000.0);
}

#define FIRMWARE_PREFIX "HDZERO_BOXPRO"
#define MAX_FIRMWARE    20

static char firmware[MAX_FIRMWARE][128];
static int firmware_count = 0, firmware_wanted = 0;

static bool is_firmware(const char *name) {
    const char *dot = strrchr(name, '.');
    return !strncmp(name, FIRMWARE_PREFIX, strlen(FIRMWARE_PREFIX)) && dot && !strcmp(dot, ".bin") && strlen(name) < sizeof(firmware[0]);
}

// HDZERO_BOXPRO-77-211-9.6.0-a24c6ad.bin -> 9.6.0-a24c6ad
static void firmware_name(const char *file, char *buf, int len) {
    int rx, va, start = 0;
    const char *s = file + strlen(FIRMWARE_PREFIX);
    if (sscanf(s, "-%d-%d-%n", &rx, &va, &start) == 2 && start)
        s += start;
    else
        s = file;
    snprintf(buf, len, "%.*s", (int)(strrchr(s, '.') - s), s);
}

static int newest_first(const struct dirent **a, const struct dirent **b) {
    return strverscmp((*b)->d_name, (*a)->d_name);
}

static int only_firmware(const struct dirent *entry) {
    return is_firmware(entry->d_name);
}

const char *const *firmware_files(void) {
    static char names[MAX_FIRMWARE][48];
    static const char *options[MAX_FIRMWARE + 2] = {"No"};
    static uint32_t looked_at = 0;
    struct dirent **list;

    if (menu_is_editing() || menu_is_working() || (looked_at && lv_tick_elaps(looked_at) < 1000))
        return options;
    looked_at = lv_tick_get();

    firmware_count = 0;
    const int found = scandir(REC_diskPATH, &list, only_firmware, newest_first);
    for (int i = 0; i < found; i++) {
        if (firmware_count < MAX_FIRMWARE) {
            strcpy(firmware[firmware_count], list[i]->d_name);
            firmware_name(list[i]->d_name, names[firmware_count], sizeof(names[0]));
            firmware_count++;
            options[firmware_count] = names[firmware_count - 1];
        }
        free(list[i]);
    }
    if (found >= 0)
        free(list);
    options[firmware_count + 1] = NULL;
    return options;
}

int get_firmware(void) { return firmware_wanted; }
void set_firmware(int i) { firmware_wanted = i; }

void text_update(char *buf, int len, int value) {
    firmware_files();
    if (firmware_count)
        snprintf(buf, len, "%d on the card", firmware_count);
    else
        snprintf(buf, len, "None on the card");
}

// The script only reports a few steps, the time in between is estimated.
static int update_progress(void) {
    static int last_step = 0;
    static uint32_t step_at = 0;
    int step = 0;

    FILE *f = fopen("/tmp/progress_goggle", "r");
    if (f) {
        if (fscanf(f, "%d", &step) != 1)
            step = last_step;
        fclose(f);
    }
    if (step != last_step) {
        last_step = step;
        step_at = lv_tick_get();
    }
    const int sec = lv_tick_elaps(step_at) / 1000;
    if (step <= 0 || step >= 100)
        return LV_CLAMP(0, step, 100);
    return step < 45 ? LV_MIN(step + sec, 45) : LV_MIN(step + sec, 99);
}

static menu_result_t do_update(void) {
    const char *file = firmware[firmware_wanted - 1];
    const int result = flash_hdzero("/tmp/GOGGLE", file, REC_diskPATH, file, "/mnt/app/script/update_boxpro.sh", false);
    firmware_wanted = 0;

    switch (result) {
    case FLASH_DONE:
        for (int i = 0; i < 3; i++) {
            beep();
            sleep(1);
        }
        return (menu_result_t){"Update complete", "Disconnect the power and connect it again", true};
    case FLASH_BAD_FILE:
        return (menu_result_t){"Broken file", "Nothing was changed, copy the file again"};
    case FLASH_CHIP_FAILED:
        return (menu_result_t){"Chip failed", "Keep the power on and update again"};
    case FLASH_NO_FILE:
        return (menu_result_t){"File not found", "Nothing was changed"};
    case FLASH_MANY_FILES:
        return (menu_result_t){"Too many files", "Keep only one firmware on the card"};
    }
    return (menu_result_t){"Update failed", "Keep the power on and update again"};
}

void install_firmware(void) {
    if (!firmware_wanted)
        return;
    unlink("/tmp/progress_goggle");
    menu_work(&(menu_work_t){"Updating", "Leave the power on", do_update, update_progress});
}

void text_version(char *buf, int len, int value) {
    static sys_version_t version;
    static bool known = false;
    if (!known)
        generate_current_version(&version);
    known = true;
    snprintf(buf, len, "%d.%d.%d%s%s", version.app_major, version.app_minor, version.app_patch, version.commit[0] ? "-" : "", version.commit);
}

static menu_result_t do_reset(void) {
    settings_reset();
    return (menu_result_t){"Settings are reset", "Disconnect the power and connect it again", true};
}

void reset_settings(void) {
    menu_work(&(menu_work_t){"Resetting", "Leave the power on", do_reset});
}

#endif
