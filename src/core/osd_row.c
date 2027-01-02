#include "core/osd_row.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/antenna_tracker.h"
#include "core/app_state.h"
#include "core/battery.h"
#include "core/common.hh"
#include "core/dvr.h"
#include "core/ht.h"
#include "core/msp_displayport.h"
#include "core/osd.h"
#include "core/osd_move.h"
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
#include "ui/menu_spring.h"
#include "ui/menu_view.h"
#include "ui/page_common.h"
#include "ui/ui_porting.h"

#define ALERT        0xFF4646 // DRAW_RED is too dark for text
#define HIDDEN       0xA0A0A0 // selected in the menu, but off
#define UPDATE_MS    500
#define HDZERO_SCALE (40.f / MENU_HUD_H) // the OSD of the drone starts at y 40

typedef struct {
    lv_obj_t *image[2];
    lv_img_dsc_t picture;
    uint32_t *pixels;
    int room; // in pixels
    hud_item_t item;
    float scale;
    bool visible, fhd;
    uint32_t drawn_at;
    spring_t x, y;
} part_t;

static part_t parts[OSD_GOGGLE_NUM];
static osd_box_t boxes[OSD_GOGGLE_NUM];
static int box_count;
static bool extra[OSD_GOGGLE_NUM]; // only shown for the menu

void osd_row_create(lv_obj_t *parent, bool fhd) {
    osd_move_create_lines(parent, fhd);
    for (int i = 0; i < OSD_GOGGLE_NUM; i++) {
        parts[i].image[fhd] = lv_img_create(parent);
        lv_obj_add_flag(parts[i].image[fhd], LV_OBJ_FLAG_HIDDEN);
    }
    osd_move_create_arrows(parent, fhd);
}

int osd_row_count(int y, int h) {
    int n = 0;
    for (int i = 0; i < box_count; i++)
        n += boxes[i].y < y + h && y < boxes[i].y + boxes[i].h;
    return n;
}

// What has nothing to show is still visible while it is selected in the menu, or while something is moved.
static bool wanted(osd_goggle_element_e element, bool has_value) {
    const bool *show = &g_setting.osd.element[element].show;
    extra[element] = menu_is_live() && !(*show && has_value);
    return (*show && (has_value || osd_move_is_on())) || menu_is_at(show);
}

static hud_item_t *add(hud_t *hud, osd_goggle_element_e element, hud_kind_t kind, uint32_t color, const char *fmt, ...) {
    const bool *show = &g_setting.osd.element[element].show;
    char text[sizeof(hud->items[0].text)];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    hud_item_t *item = menu_hud_item(hud, element, kind, *show ? color : HIDDEN, "%s", text);
    item->marked = menu_is_at(show) || osd_move_is_at(element);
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
    const int now = percent <= 20 ? 2 : percent <= 40 ? 1
                                                      : 0;
    const int before = percent <= 30 ? 2 : percent <= 50 ? 1
                                                         : 0; // doesn't flicker between two colors
    weak = LV_CLAMP(now, weak, before);
    return g_setting.osd.signal_colors ? colors[weak] : normal();
}

static void add_battery(hud_t *hud, bool visible) {
    const bool silenced = battery_is_low() && battery_is_silenced();
    const bool low = battery_is_low() && g_setting.power.warning_type != SETTING_POWER_WARNING_TYPE_BEEP;
    const bool warn = silenced || (low && g_setting.osd.element[OSD_GOGGLE_BATTERY_LOW].show);
    const bool per_cell = g_setting.power.osd_display_mode == SETTING_POWER_OSD_DISPLAY_MODE_CELL;
    const int mv = battery_get_millivolts(per_cell);
    char volt[16];
    if (per_cell)
        snprintf(volt, sizeof(volt), "%d.%02dV/C", mv / 1000, mv % 1000 / 10);
    else
        snprintf(volt, sizeof(volt), "%d.%dV", mv / 1000, mv % 1000 / 100);

    if (wanted(OSD_GOGGLE_BATTERY_LOW, low) || silenced)
        add(hud, OSD_GOGGLE_BATTERY_LOW, HUD_TEXT, ALERT, "Low battery %s", volt)->changing = true;
    // the warning takes its place in the row
    const bool replaced = warn && !osd_move_is_on() && !osd_is_moved(OSD_GOGGLE_BATTERY_LOW);
    if (visible && !replaced && wanted(OSD_GOGGLE_BATTERY_VOLTAGE, true))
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

static void add_time_left(hud_t *hud) {
    if (wanted(OSD_GOGGLE_TIME_LEFT, g_sdcard_enable))
        add(hud, OSD_GOGGLE_TIME_LEFT, HUD_TEXT, normal(), "SD %d min", g_sdcard_enable ? dvr_minutes_left() : 0)->changing = true;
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
        extra[OSD_GOGGLE_ANT0] = menu_is_live() && !(any && hdzero);
        hud_item_t *item = add(hud, OSD_GOGGLE_ANT0, HUD_ANTENNAS, normal(), "%s", "");
        item->color = any ? normal() : HIDDEN;
        item->bars = bars;
        memcpy(item->level, level, bars * sizeof(level[0]));
    }

    const bool has_temp = hdzero && vtxTempInfo & 0x80;
    if (wanted(OSD_GOGGLE_VTX_TEMP, has_temp)) {
        const int heat = has_temp ? LV_CLAMP(1, vtxTempInfo & 0xF, 8) : 1;
        const uint32_t color = heat == 8 ? ALERT : heat == 7 ? 0xFF8000
                                                             : normal();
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

static void add_tracker(hud_t *hud) {
    static const char *const hints[] = {"No GPS", "Move drone away", "Look at drone, center"};
    const tracker_state_t state = tracker_get_state();
    if (!wanted(OSD_GOGGLE_TRACKER, true))
        return;
    if (state == TRACKER_ON)
        add(hud, OSD_GOGGLE_TRACKER, HUD_TRACKER, normal(), "%s", "")->level[0] = tracker_get_angle(ht_get_direction());
    else
        add(hud, OSD_GOGGLE_TRACKER, HUD_TEXT, normal(), "%s", hints[state]);
}

static void extra_to_end(hud_t *hud) {
    static hud_t from;
    from = *hud;
    hud->count = 0;
    for (int last = 0; last < 2; last++)
        for (int i = 0; i < from.count; i++)
            if (extra[from.items[i].element] == last)
                hud->items[hud->count++] = from.items[i];
}

static void collect(hud_t *hud) {
    const bool preview = g_app_state == APP_STATE_OSD_ELEMENT_PREV;
    const bool hdzero = g_source_info.source == SOURCE_HDZERO, analog = g_source_info.source == SOURCE_AV_MODULE && source_has_tuner();
    const bool visible = preview || g_setting.osd.is_visible;

    static const float sizes[] = {.65f, .8f, 1};
    memset(hud, 0, sizeof(*hud));
    hud->scale = sizes[LV_CLAMP(0, g_setting.osd.size, 2)];
    if (hdzero)
        hud->scale = LV_MIN(hud->scale, HDZERO_SCALE);

    if (channel_osd_mode & 0x80)
        menu_hud_item(hud, OSD_GOGGLE_CHANNEL, HUD_TEXT, normal(), "To %s?", channel2str(hdzero, g_setting.source.hdzero_band, channel_osd_mode & 0x7F));
    else if (visible && (hdzero || analog || osd_move_is_on()) && wanted(OSD_GOGGLE_CHANNEL, true))
        add(hud, OSD_GOGGLE_CHANNEL, HUD_TEXT, normal(), "%s",
            channel2str(hdzero, g_setting.source.hdzero_band, (hdzero ? g_setting.scan.channel : g_setting.source.analog_channel) & 0x7F));

    if (visible && g_setting.osd.name[0])
        menu_hud_item(hud, OSD_GOGGLE_NAME, HUD_TEXT, normal(), "%s", g_setting.osd.name)->marked = osd_move_is_at(OSD_GOGGLE_NAME);

    add_battery(hud, visible);
    if (visible) {
        add_reception(hud, hdzero, analog);
        if (wanted(OSD_GOGGLE_LATENCY_LOCK, g_latency_locked))
            add(hud, OSD_GOGGLE_LATENCY_LOCK, HUD_TEXT, normal(), "Locked");
        if (wanted(OSD_GOGGLE_TOPFAN_SPEED, true))
            add(hud, OSD_GOGGLE_TOPFAN_SPEED, HUD_TEXT, normal(), "Fan %d", fan_speed.top);
        add_clock(hud);
        if (g_setting.storage.selftest) {
            add(hud, OSD_GOGGLE_TEMP_TOP, HUD_TEXT, normal(), "T:%d-%d", fan_speed.top, g_temperature.top / 10);
#ifndef HDZBOXPRO
            add(hud, OSD_GOGGLE_TEMP_LEFT, HUD_TEXT, normal(), "L:%d-%d", fan_speed.left, g_temperature.left / 10);
            add(hud, OSD_GOGGLE_TEMP_RIGHT, HUD_TEXT, normal(), "R:%d-%d", fan_speed.right, g_temperature.right / 10);
#endif
        }
        add_recording(hud);
        add_time_left(hud);
        add_tracker(hud);
    }
    if (wanted(OSD_GOGGLE_VRX_TEMP, g_temperature.is_overheat))
        add(hud, OSD_GOGGLE_VRX_TEMP, HUD_TEXT, ALERT, "Goggles too hot");
    if (menu_is_live())
        extra_to_end(hud); // no gaps when they are gone
}

// 1.5 times, without half transparent pixels: they can't be mixed with the video
static void scale_up(uint32_t *to, const uint32_t *from, int w, int h) {
    const int out_w = w + w / 2, out_h = h + h / 2;
    ui_scale(to, out_w, from, w, w, h);
    for (int i = 0; i < out_w * out_h; i++)
        if (to[i] >> 24)
            to[i] = to[i] & 0xFFFFFF ? to[i] | 0xFF000000 : 0xFF010101;
}

static void draw(part_t *p, const hud_item_t *item, float scale, bool fhd) {
    const int w = menu_hud_width(item, scale), h = menu_hud_height(scale);
    static uint32_t small[MENU_HUD_W * MENU_HUD_H];
    const int out_w = fhd ? w + w / 2 : w, out_h = fhd ? h + h / 2 : h;

    if (out_w * (out_h + 1) > p->room) {
        p->room = out_w * (out_h + 1);
        free(p->pixels);
        p->pixels = malloc(p->room * sizeof(*p->pixels));
    }
    menu_hud_draw(small, item, scale);
    if (fhd)
        scale_up(p->pixels, small, w, h);
    else
        memcpy(p->pixels, small, w * h * sizeof(*small));

    p->picture.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    p->picture.header.w = out_w, p->picture.header.h = out_h;
    p->picture.data = (const uint8_t *)p->pixels;
    p->picture.data_size = out_w * out_h * sizeof(*p->pixels);
    lv_img_set_src(p->image[fhd], &p->picture);
    lv_obj_clear_flag(p->image[fhd], LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(p->image[fhd]);
}

static void update_part(part_t *p, const hud_item_t *item, float scale, bool fhd) {
    const bool urgent = !p->visible || p->fhd != fhd || p->scale != scale || item->element == OSD_GOGGLE_CHANNEL || item->kind == HUD_TRACKER || menu_is_live();
    if (!urgent && lv_tick_elaps(p->drawn_at) < UPDATE_MS)
        return;
    if (p->visible && p->fhd == fhd && p->scale == scale && !memcmp(&p->item, item, sizeof(*item)))
        return;
    if (p->visible && p->fhd != fhd)
        lv_obj_add_flag(p->image[p->fhd], LV_OBJ_FLAG_HIDDEN);
    draw(p, item, scale, fhd);
    p->item = *item;
    p->scale = scale, p->fhd = fhd;
    p->drawn_at = lv_tick_get();
}

static void place_part(part_t *p, const osd_box_t *box, float dt, int pad) {
    spring_to(&p->x, box->x, SPRING_TEXT);
    spring_to(&p->y, box->y, SPRING_TEXT);
    if (!p->visible || !menu_is_live()) {
        spring_snap(&p->x, box->x);
        spring_snap(&p->y, box->y);
    } else {
        spring_step(&p->x, .5f, dt);
        spring_step(&p->y, .5f, dt);
    }
    const int x = lroundf(p->x.p) - MENU_HUD_MARGIN, y = lroundf(p->y.p);
    lv_obj_set_pos(p->image[p->fhd], (p->fhd ? x * 3 / 2 : x) - pad, (p->fhd ? y * 3 / 2 : y) - pad);
}

void osd_row_update(bool fhd) {
    static uint32_t updated_at;
    bool wanted_now[OSD_GOGGLE_NUM] = {false};
    hud_t hud;

    const float dt = LV_CLAMP(1, lv_tick_elaps(updated_at), 50) / 1000.f;
    updated_at = lv_tick_get();
    if (g_setting.osd.element[OSD_GOGGLE_TRACKER].show && g_source_info.source == SOURCE_HDZERO)
        tracker_read_osd(fc_osd, lv_tick_get());
    collect(&hud);
    const int pad = lv_obj_get_style_pad_left(lv_obj_get_parent(parts[0].image[fhd]), 0);
    for (int i = 0; i < hud.count; i++) {
        part_t *p = &parts[hud.items[i].element];
        update_part(p, &hud.items[i], hud.scale, fhd);
        boxes[i] = (osd_box_t){hud.items[i].element, 0, 0, menu_hud_width(&p->item, p->scale) - 2 * MENU_HUD_MARGIN, menu_hud_height(p->scale), menu_is_live() && extra[hud.items[i].element]};
    }
    box_count = hud.count;
    osd_place_all(boxes, box_count, hud.scale, fhd ? pad * 2 / 3 : pad);
    for (int i = 0; i < box_count; i++) {
        part_t *p = &parts[boxes[i].element];
        place_part(p, &boxes[i], dt, pad);
        p->visible = wanted_now[boxes[i].element] = true;
    }
    for (int i = 0; i < OSD_GOGGLE_NUM; i++) {
        if (parts[i].visible && !wanted_now[i]) {
            lv_obj_add_flag(parts[i].image[parts[i].fhd], LV_OBJ_FLAG_HIDDEN);
            parts[i].visible = false;
        }
    }
    osd_move_update(boxes, box_count, fhd, pad);
}
