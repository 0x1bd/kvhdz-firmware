#include "core/osd_row.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core/app_state.h"
#include "core/battery.h"
#include "core/common.hh"
#include "core/dvr.h"
#include "core/msp_displayport.h"
#include "core/osd.h"
#include "core/settings.h"
#include "core/source.h"
#include "driver/dm5680.h"
#include "driver/fans.h"
#include "driver/hardware.h"
#include "driver/nct75.h"
#include "driver/rtc.h"
#include "driver/rtc6715.h"
#include "ui/menu_colors.h"
#include "ui/menu_draw.h"
#include "ui/menu_hud.h"
#include "ui/menu_view.h"
#include "ui/page_common.h"
#include "ui/ui_porting.h"

#define ALERT        0xFF4646 // DRAW_RED is too dark for text
#define HIDDEN       0xA0A0A0 // selected in the menu, but off
#define UPDATE_MS    500
#define HDZERO_SCALE (40.f / MENU_HUD_H) // the OSD of the drone starts at y 40

static uint32_t pixels[MENU_HUD_W * MENU_HUD_H];
static lv_img_dsc_t picture = {.header.cf = LV_IMG_CF_TRUE_COLOR, .data = (const uint8_t *)pixels};
static lv_obj_t *image[2];

#ifndef HDZBOXPRO
static uint32_t large_pixels[MENU_HUD_W * 3 / 2 * (MENU_HUD_H * 3 / 2)];
#endif

void osd_row_create(lv_obj_t *parent, bool fhd) {
    image[fhd] = lv_img_create(parent);
    lv_obj_add_flag(image[fhd], LV_OBJ_FLAG_HIDDEN);
}

static const setting_osd_goggle_element_position_t *place(void) {
    return g_setting.osd.embedded_mode == EMBEDDED_16x9 ? &g_setting.osd.row.mode_16_9 : &g_setting.osd.row.mode_4_3;
}

int osd_row_y(void) {
    return place()->y;
}

// What has nothing to show is still visible while it is selected in the menu.
static bool wanted(osd_goggle_element_e element, bool has_value) {
    const bool *show = &g_setting.osd.element[element].show;
    return (*show && has_value) || menu_is_at(show);
}

static hud_item_t *add(hud_t *hud, osd_goggle_element_e element, hud_kind_t kind, uint32_t color, const char *fmt, ...) {
    const bool *show = &g_setting.osd.element[element].show;
    char text[sizeof(hud->items[0].text)];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    hud_item_t *item = menu_hud_item(hud, kind, *show ? color : HIDDEN, "%s", text);
    item->marked = menu_is_at(show);
    return item;
}

static uint32_t normal(void) {
    return osd_colors[g_setting.osd.color];
}

static int signal_level(void) {
    static int shown = 0;
    const float level = rtc6715.quality * 5;
    if (g_setting.osd.signal_bar)
        return LV_CLAMP(0, lroundf(level * 4) * 5, 100);
    if (fabsf(level - shown) > .7f) // doesn't flicker between two levels
        shown = LV_CLAMP(0, lroundf(level), 5);
    return shown;
}

static uint32_t signal_color(int percent) {
    const uint32_t colors[] = {normal(), 0xFF8000, ALERT};
    static int weak = 0;
    const int now = percent <= 20 ? 2 : percent <= 40 ? 1 : 0;
    const int before = percent <= 30 ? 2 : percent <= 50 ? 1 : 0; // doesn't flicker between two colors
    weak = LV_CLAMP(now, weak, before);
    return g_setting.osd.signal_colors ? colors[weak] : normal();
}

static void add_battery(hud_t *hud, bool visible, bool warn) {
    const bool per_cell = g_setting.power.osd_display_mode == SETTING_POWER_OSD_DISPLAY_MODE_CELL;
    const int mv = battery_get_millivolts(per_cell);
    char volt[16];
    if (per_cell)
        snprintf(volt, sizeof(volt), "%d.%02dV/C", mv / 1000, mv % 1000 / 10);
    else
        snprintf(volt, sizeof(volt), "%d.%dV", mv / 1000, mv % 1000 / 100);

    if (warn)
        add(hud, OSD_GOGGLE_BATTERY_LOW, HUD_TEXT, ALERT, "Low battery %s", volt)->changing = true;
    else if (visible && wanted(OSD_GOGGLE_BATTERY_VOLTAGE, true))
        add(hud, OSD_GOGGLE_BATTERY_VOLTAGE, HUD_TEXT, battery_is_low() ? ALERT : battery_get_color(normal()), "%s", volt)->changing = true;
}

static void add_recording(hud_t *hud) {
    static bool was_recording = false;
    static uint32_t since;
    if (dvr_is_recording && !was_recording)
        since = lv_tick_get();
    was_recording = dvr_is_recording;

    const bool no_card = !g_sdcard_enable || !g_sdcard_ready;
    if (!wanted(OSD_GOGGLE_SD_REC, no_card || dvr_is_recording))
        return;
    const int s = dvr_is_recording ? lv_tick_elaps(since) / 1000 : 0;
    if (no_card)
        add(hud, OSD_GOGGLE_SD_REC, HUD_TEXT, normal(), "No SD");
    else if (s < 3600)
        add(hud, OSD_GOGGLE_SD_REC, HUD_RECORDING, normal(), "%d:%02d", s / 60, s % 60)->changing = true;
    else
        add(hud, OSD_GOGGLE_SD_REC, HUD_RECORDING, normal(), "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60)->changing = true;
}

static void add_reception(hud_t *hud, bool hdzero, bool analog) {
    const bool at_colors = menu_is_at(&g_setting.osd.signal_colors);
    const bool at_signal = at_colors || menu_is_at(&g_setting.osd.signal_bar);
    if (wanted(OSD_GOGGLE_VLQ, hdzero || analog) || at_signal) {
        const bool bar = g_setting.osd.signal_bar;
        int signal = 0;
        if (analog)
            signal = signal_level();
        else if (hdzero && (rx_status[0].rx_valid || rx_status[1].rx_valid))
            signal = bar ? LV_MIN(link_quality, 8) * 100 / 8 : (LV_MIN(link_quality, 8) * 5 + 7) / 8;
        if (at_colors) // shows what a weak signal looks like
            signal = bar ? 40 : 2;
        hud_item_t *item = add(hud, OSD_GOGGLE_VLQ, bar ? HUD_METER : HUD_SIGNAL, signal_color(bar ? signal : signal * 20), "%s", "");
        item->level[0] = signal;
        item->marked |= at_signal;
    }

    const bool at_antennas = menu_is_at(&g_setting.osd.element[OSD_GOGGLE_ANT0].show);
    int level[4], bars = 0;
    bool any = false;
    for (int i = 0; i < 4; i++) {
        any |= g_setting.osd.element[OSD_GOGGLE_ANT0 + i].show;
        if (wanted(OSD_GOGGLE_ANT0 + i, hdzero) || at_antennas)
            level[bars++] = rx_status[i / 2].rx_valid ? RSSI2Ant(rx_status[i / 2].rx_rssi[!(i % 2)]) - 1 : 0;
    }
    if (bars) {
        hud_item_t *item = add(hud, OSD_GOGGLE_ANT0, HUD_ANTENNAS, normal(), "%s", "");
        item->color = any ? normal() : HIDDEN;
        item->bars = bars;
        memcpy(item->level, level, bars * sizeof(level[0]));
    }

    const bool has_temp = hdzero && vtxTempInfo & 0x80;
    if (wanted(OSD_GOGGLE_VTX_TEMP, has_temp)) {
        const int heat = has_temp ? LV_CLAMP(1, vtxTempInfo & 0xF, 8) : 1;
        const uint32_t color = heat == 8 ? ALERT : heat == 7 ? 0xFF8000 : normal();
        add(hud, OSD_GOGGLE_VTX_TEMP, HUD_TEXT, color, "VTX %d", heat);
    }
}

static void add_clock(hud_t *hud) {
    char date[32], time[32], format[8];
    rtc_get_clock_osd_str(date, sizeof(date), time, sizeof(time), format, sizeof(format));
    char *seconds = strrchr(time, ':');
    if (seconds && seconds != strchr(time, ':'))
        *seconds = 0;
    if (wanted(OSD_GOGGLE_CLOCK_TIME, true))
        add(hud, OSD_GOGGLE_CLOCK_TIME, HUD_TEXT, normal(), format[0] && format[0] != ' ' ? "%s %s" : "%s", time, format);
    if (wanted(OSD_GOGGLE_CLOCK_DATE, true))
        add(hud, OSD_GOGGLE_CLOCK_DATE, HUD_TEXT, normal(), "%s", date);
}

static void collect(hud_t *hud) {
    const bool preview = g_app_state == APP_STATE_OSD_ELEMENT_PREV;
    const bool hdzero = g_source_info.source == SOURCE_HDZERO, analog = g_source_info.source == SOURCE_AV_MODULE && source_has_tuner();
    const bool visible = preview || g_setting.osd.is_visible;

    static const float sizes[] = {.65f, .8f, 1};
    memset(hud, 0, sizeof(*hud));
    hud->x = place()->x;
    hud->scale = sizes[LV_CLAMP(0, g_setting.osd.size, 2)];
    if (hdzero)
        hud->scale = LV_MIN(hud->scale, HDZERO_SCALE);

    if (channel_osd_mode & 0x80)
        menu_hud_item(hud, HUD_TEXT, normal(), "To %s?", channel2str(hdzero, g_setting.source.hdzero_band, channel_osd_mode & 0x7F));
    else if (visible && (hdzero || analog) && wanted(OSD_GOGGLE_CHANNEL, true))
        add(hud, OSD_GOGGLE_CHANNEL, HUD_TEXT, normal(), "%s",
            channel2str(hdzero, g_setting.source.hdzero_band, (hdzero ? g_setting.scan.channel : g_setting.source.analog_channel) & 0x7F));

    if (visible && g_setting.osd.name[0])
        menu_hud_item(hud, HUD_TEXT, normal(), "%s", g_setting.osd.name);

    const bool low = battery_is_low() && g_setting.power.warning_type != SETTING_POWER_WARNING_TYPE_BEEP;
    add_battery(hud, visible, wanted(OSD_GOGGLE_BATTERY_LOW, low) || (battery_is_low() && battery_is_silenced()));
    if (visible) {
        add_recording(hud);
        add_reception(hud, hdzero, analog);
        if (wanted(OSD_GOGGLE_LATENCY_LOCK, g_latency_locked))
            add(hud, OSD_GOGGLE_LATENCY_LOCK, HUD_TEXT, normal(), "Locked");
        if (wanted(OSD_GOGGLE_TOPFAN_SPEED, true))
            add(hud, OSD_GOGGLE_TOPFAN_SPEED, HUD_TEXT, normal(), "Fan %d", fan_speed.top);
        add_clock(hud);
        if (g_setting.storage.selftest && wanted(OSD_GOGGLE_TEMP_TOP, true))
            menu_hud_item(hud, HUD_TEXT, normal(), "T:%d-%d", fan_speed.top, g_temperature.top / 10);
    }
    if (wanted(OSD_GOGGLE_VRX_TEMP, g_temperature.is_overheat))
        add(hud, OSD_GOGGLE_VRX_TEMP, HUD_TEXT, ALERT, "Goggles too hot");
}

static void show(bool fhd, hud_area_t area) {
    lv_obj_t *obj = image[fhd];
    if (!area.w) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
#ifndef HDZBOXPRO
    if (fhd) {
        const int w = area.w + area.w / 2;
        ui_scale(large_pixels, w, pixels, area.w, area.w, area.h);
        area.w = w, area.h += area.h / 2;
    }
    picture.data = (const uint8_t *)(fhd ? large_pixels : pixels);
#endif
    picture.header.w = area.w, picture.header.h = area.h;
    picture.data_size = area.w * area.h * 4;
    lv_img_set_src(obj, &picture);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(obj);
}

void osd_row_update(bool fhd) {
    static hud_t shown;
    static uint32_t drawn_at;
    static hud_area_t area;
    static bool was_fhd;
    hud_t hud;

    collect(&hud);
    const bool urgent = fhd != was_fhd || hud.count != shown.count || hud.x != shown.x ||
                        hud.scale != shown.scale || strcmp(hud.items[0].text, shown.items[0].text);
    if (urgent || (memcmp(&hud, &shown, sizeof(hud)) && (menu_is_live() || lv_tick_elaps(drawn_at) >= UPDATE_MS))) {
        area = menu_hud_draw(pixels, &hud);
        shown = hud;
        was_fhd = fhd;
        drawn_at = lv_tick_get();
        show(fhd, area);
    }
    const int y = place()->y;
    lv_obj_set_pos(image[fhd], fhd ? area.x * 3 / 2 : area.x, fhd ? y * 3 / 2 : y);
}
