#include "ui/menu_view.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <lvgl/lvgl.h>
#include <minIni.h>

#include "core/app_state.h"
#include "core/battery.h"
#include "core/common.hh"
#include "core/input_actions.h"
#include "core/osd.h"
#include "core/osd_move.h"
#include "core/scan.h"
#include "core/sdcard_tools.h"
#include "core/settings.h"
#include "core/source.h"
#include "ui/menu_colors.h"
#include "ui/menu_draw.h"
#include "ui/menu_editor.h"
#include "ui/menu_items.h"
#include "ui/menu_scan.h"
#include "ui/menu_screen.h"
#include "ui/menu_spring.h"
#include "ui/page_common.h"
#include "ui/ui_porting.h"
#include "util/sdcard.h"

#define FPS          ((int)(1000 / UI_REFRESH_MS))
#define OPENING_MS   250
#define BASE_Y       412
#define FLOOR_Y      (BASE_Y - 78)
#define ROW_H        74
#define MAP_X        332
#define MAP_WIDTH    733
#define TIP          41 // slab edge to the middle of the pointer
#define SCALE_X      500
#define SCALE_WIDTH  480
#define MAX_TICKS    80
#define MAX_CHANNELS ANALOG_CHANNEL_NUM
#define MAX_VISIBLE  (MENU_LIST_MAX + 1) // and Back

enum {
    SLOT_BARS = 0,
    SLOT_SLAB = 90,
    SLOT_TOPICS,
    SLOT_CHANNEL = 105,
    SLOT_ITEMS = 107,
    SLOT_OPTIONS = 140,
    SLOT_STATUS = 150,
};

typedef struct {
    const char *name;
    int number, freq;
} channel_t;

static channel_t channels[MAX_CHANNELS];
static int channel_count = 0;
static int cursor = 0;

static const menu_item_t *visible[MAX_VISIBLE];
static int visible_count = 0;

// row 0 is the channel, the others are menu_topics
static int row = 0, item = 0, level = 1;
static int last_item[MAX_VISIBLE];
static int value_before = 0;

// open MENU_LIST or MENU_LIVE entry and where it was opened
static const menu_item_t *opened = NULL, *live = NULL;
static int item_above = 0;
static const menu_screen_t *screen = NULL;
static const menu_item_t back_item = {.name = "Back", .type = MENU_ACTION};

static spring_t s_slab, s_row, s_item, s_value, s_map, s_open, s_edit, s_bar[MAX_CHANNELS];
static spring_t *const springs[] = {&s_slab, &s_row, &s_item, &s_value, &s_map, &s_open, &s_edit};

static bool owns_screen = false, repaint = false, changed = false, moving = false;
static bool leaving = false, kept = false, keep_place = false, autoscan = false;
static double last_frame = 0, next_frame = 0;
static menu_rows_t strip;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static bool has_channels(void) {
    return g_source_info.source == SOURCE_HDZERO || (g_source_info.source == SOURCE_AV_MODULE && source_has_tuner());
}

static int tuned_number(void) {
    return g_source_info.source == SOURCE_HDZERO ? g_setting.scan.channel & 0x7F : g_setting.source.analog_channel;
}

static int by_freq(const void *a, const void *b) {
    const channel_t *l = a, *r = b;
    return l->freq != r->freq ? l->freq - r->freq : l->number - r->number;
}

static int freq_of(const char *name) {
    for (int i = 1; i <= ANALOG_CHANNEL_NUM; i++)
        if (!strcmp(channel2str(0, 0, i), name))
            return analog_channel_freq(i);
    return 0;
}

static int tuned_index(void) {
    for (int i = 0; i < channel_count; i++)
        if (channels[i].number == tuned_number())
            return i;
    return 0;
}

static void load_channels(void) {
    static int last_source = -1, last_band = -1, last_tuner = -1;
    const int source = g_source_info.source, band = g_setting.source.hdzero_band, tuner = has_channels();

    if (source == last_source && band == last_band && tuner == last_tuner)
        return;
    last_source = source, last_band = band, last_tuner = tuner;

    const bool hdzero = source == SOURCE_HDZERO;
    channel_count = !has_channels() ? 0 : hdzero ? HDZERO_CHANNEL_NUM
                                                 : ANALOG_CHANNEL_NUM;
    for (int i = 0; i < channel_count; i++) {
        const char *name = channel2str(hdzero, band, i + 1);
        channels[i] = (channel_t){name, i + 1, hdzero ? freq_of(name) : analog_channel_freq(i + 1)};
    }
    qsort(channels, channel_count, sizeof(channels[0]), by_freq);
    cursor = tuned_index();
    changed = true;
}

static void tune(int index) {
    const int number = channels[index].number;
    if (number == tuned_number())
        return;
    if (g_source_info.source == SOURCE_HDZERO) {
        g_setting.scan.channel = number;
        ini_putl("scan", "channel", number, SETTING_INI);
    } else {
        g_setting.source.analog_channel = number;
        ini_putl("source", "analog_channel", number, SETTING_INI);
    }
}

static float channel_x(int i) {
    const float room = (float)MAP_WIDTH / (channel_count - 1);
    return MAP_X + i * room;
}

static const char *channel_state(int i, uint32_t *color) {
    const float v = menu_scan_level(channels[i].number);
    *color = DRAW_LIGHT;
    if (channels[i].number == tuned_number())
        return "Selected";
    if (v < 0)
        return "";
    if (v > .6f) {
        *color = DRAW_RED;
        return "In use";
    }
    return v > .3f ? "Weak signal" : "Free";
}

static bool step(float dt) {
    bool go = false;
    for (int i = 0; i < (int)(sizeof(springs) / sizeof(springs[0])); i++)
        go |= spring_step(springs[i], springs[i] == &s_slab ? .1f : .0005f, dt);
    for (int i = 0; i < channel_count; i++)
        go |= spring_step(&s_bar[i], .1f, dt);
    return go;
}

static const menu_item_t *current(void) {
    return row && visible_count ? visible[item] : NULL;
}

static void load_items(void) {
    const menu_item_t *edited = level == 2 ? current() : NULL;
    visible_count = 0;
    if (row) {
        const bool own_list = opened && opened->items;
        const menu_item_t *list = own_list ? opened->items : menu_topics[row - 1].items;
        const int count = own_list ? opened->count : menu_topics[row - 1].count;
        for (int i = 0; i < count; i++)
            if (menu_item_shown(&list[i]))
                visible[visible_count++] = &list[i];
        if (level)
            visible[visible_count++] = &back_item;
    }
    item = LV_CLAMP(0, item, LV_MAX(0, visible_count - 1));

    // It can disappear while it's being changed, like when the card is pulled out
    if (edited && current() != edited) {
        level = 1;
        for (int i = 0; i < visible_count; i++)
            if (visible[i] == edited)
                item = i, level = 2;
    }
}

static float hump(float distance, float reach) {
    const float d = fminf(1, fabsf(distance) / reach);
    return (1 - d * d) * (1 - d * d);
}

static float row_y(float d, float *away) {
    *away = fminf(1, fabsf(d));
    return BASE_Y + d * ROW_H + (d > 0 ? *away * 24 : -*away * 22);
}

static float row_alpha(float d) {
    return LV_CLAMP(0, 2 * (4 - fabsf(d)), 1);
}

static int item_steps(const menu_item_t *m) {
    return (m->max - m->min) / m->step;
}

static float scale_x(const menu_item_t *m, int value) {
    return SCALE_X + (float)SCALE_WIDTH * (value - m->min) / (m->max - m->min);
}

static int widest_option(const menu_item_t *m, int size) {
    const char *const *options = menu_item_options(m);
    int widest = 0;
    for (int i = 0; options[i]; i++)
        widest = LV_MAX(widest, draw_text_width(options[i], size));
    return widest;
}

static int option_size(const menu_item_t *m) {
    int size = 92;
    while (size > 52 && widest_option(m, size) > 640)
        size -= 8;
    return size;
}

static float slab_target(void) {
    const menu_item_t *m = current();
    if (!level)
        return 36;
    if (!row)
        return channel_x(cursor) - TIP;
    if (level == 1)
        return 470;
    if (m->type == MENU_NUMBER)
        return scale_x(m, menu_item_get(m)) - TIP;

    return LV_MIN(880, 1240 - 70 - widest_option(m, option_size(m)));
}

static void draw_map(float tip) {
    if (channel_count < 2)
        return;
    const bool open = !row && level;
    const float room = (float)MAP_WIDTH / (channel_count - 1);
    const float reach = LV_MIN(room, 40), thick = LV_MIN(room * .6f, 14);
    const int tuned = tuned_index(), middle = open ? cursor : tuned;

    for (int i = 0; i < channel_count; i++) {
        const float x = channel_x(i), v = LV_CLAMP(0, menu_scan_level(channels[i].number), 1);
        const float near = open ? hump(x - tip, LV_MAX(room, 16) * 4) : 0;
        const float at = open ? LV_CLAMP(0, 1 - fabsf(x - tip) / reach, 1) : i == tuned;
        const float stiffness = LV_CLAMP(110, 460 - 16 * abs(i - middle), 460);
        const float height = (10 + v * 235 + near * 20 + at * 22) * (level ? 1 : .5f);
        const float h = spring_to(&s_bar[i], row ? 0 : height, stiffness, 1.5f * sqrtf(stiffness));
        const uint32_t color = i == tuned ? DRAW_WHITE : v > .3f ? DRAW_LIGHT
                                                                 : DRAW_TICK;

        draw_bar(x, FLOOR_Y - 7 - LV_MAX(0, h), h < 1 ? FLOOR_Y - 7 : FLOOR_Y - 7 + at * 19, thick + at * 5, draw_mix(color, draw_accent, at));
    }
}

static void draw_scale(const menu_item_t *m, float tip) {
    const int ticks = LV_MIN(item_steps(m), MAX_TICKS);
    for (int i = 0; i <= ticks; i++) {
        const float x = SCALE_X + (float)SCALE_WIDTH * i / ticks;
        draw_bar(x, FLOOR_Y - 23 - hump(x - tip, 70) * 26, FLOOR_Y - 7, ticks > 40 ? 3.5f : 8, DRAW_TICK);
    }
    draw_bar(scale_x(m, value_before), FLOOR_Y - 85, FLOOR_Y - 7, ticks > 40 ? 3.5f : 8, DRAW_WHITE);
    draw_bar(tip, FLOOR_Y - 112, FLOOR_Y + 12, 14, draw_accent);
}

static void draw_items(float hidden) {
    const float position = spring_to(&s_item, item, SPRING_TEXT);
    const float edit = spring_to(&s_edit, level == 2, 380, 36);
    char text[48];

    for (int i = 0; i < visible_count; i++) {
        const menu_item_t *m = visible[i];
        const float d = i - position;
        float away, y = row_y(d, &away);
        if (d <= -4 || d >= 4)
            continue;
        if (!level)
            away = i != item, y -= i == item ? 8 : 0;

        // the edited entry moves to the left, the others make room
        const bool on = away < .5f, edited = i == item && level;
        const float move = edited ? edit : 0;
        float size = level ? 72 - away * 20 : 52;
        size += (draw_text_fit(m->name, 92, 400) - size) * move;
        const float alpha = row_alpha(d) * (1 - hidden) * (edited ? 1 : 1 - edit);

        draw_text(520 - 440 * move, y, size, on ? DRAW_WHITE : DRAW_LIGHT, false, alpha * (level || on ? 1 : .75f), "%s", m->name);
        if (level == 2 && edited)
            continue;
        menu_item_text(m, menu_item_get(m), text, sizeof(text));
        const float fit = draw_text_fit(text, size, 690 - draw_text_width(m->name, 72));
        draw_text(1240, y, fit, on ? DRAW_WHITE : DRAW_GRAY, true, alpha, "%s", text);
    }
}

static void draw_sample(uint32_t color) {
    char volt[32], text[48];
    battery_get_voltage_str(volt);
    const char *channel = channel_count ? channels[tuned_index()].name : "";
    snprintf(text, sizeof(text), "%s  %s  %s", channel, volt, g_setting.osd.name);
    draw_text(520, BASE_Y + ROW_H + 24, draw_text_fit(text, 52, 560), color, false, LV_CLAMP(0, s_edit.p, 1), "%s", text);
}

static void draw_value(const menu_item_t *m) {
    const bool number = m->type == MENU_NUMBER;
    const float value = spring_to(&s_value, menu_item_get(m), SPRING_TEXT);
    char text[48];

    if (level < 2)
        return;
    if (number) {
        menu_item_text(m, (int)lroundf(value / m->step) * m->step, text, sizeof(text));
        const bool small = m->text;
        draw_text(1240, BASE_Y + (small ? 8 : 20), small ? 92 : 120, DRAW_WHITE, true, 1, "%s", text);
        return;
    }
    if (m->sample)
        draw_sample(m->sample[menu_item_get(m)]);
    const char *const *options = menu_item_options(m);
    const int size = option_size(m);
    for (int i = 0; options[i]; i++) {
        const float d = i - value;
        float away;
        const float y = row_y(d, &away), alpha = row_alpha(d);
        if (d <= -4 || d >= 4)
            continue;
        const bool usable = !m->usable || i < m->usable();
        draw_text(1240, y, size - away * (size - 52), !usable ? DRAW_GRAY : away < .5f ? DRAW_WHITE : DRAW_LIGHT, true, alpha, "%s", options[i]);
        if (!usable)
            draw_text(1240 - widest_option(m, 52) - 36, y, 40, DRAW_GRAY, true, alpha, "%s", m->needs);
    }
}

static void draw_status(void) {
    static const char *const sources[] = {"HDZero", "HDMI in", "AV in", "Analog"};
    char volt[32], card[32];
    int x = 1240;

    battery_get_voltage_str(volt);
    draw_text(x, 72, 40, battery_is_low() ? DRAW_RED : DRAW_LIGHT, true, 1, "%s", volt);
    x -= draw_text_width(volt, 40) + 36;

    const bool full = g_sdcard_enable && sdcard_is_full();
    if (sdcard_is_repairing())
        snprintf(card, sizeof(card), "Checking SD");
    else if (full || !g_sdcard_enable)
        snprintf(card, sizeof(card), "%s", full ? "SD full" : "No SD");
    else
        snprintf(card, sizeof(card), "%.0f GB", sdcard_free_size() / 1024.0);
    draw_text(x, 72, 40, full ? DRAW_RED : DRAW_GRAY, true, 1, "%s", card);
    x -= draw_text_width(card, 40) + 36;

    draw_text(x, 72, 40, DRAW_GRAY, true, 1, "%s", sources[g_source_info.source]);
}

static void draw_scene(void) {
    load_channels();
    load_items();

    const menu_item_t *m = level == 2 ? current() : NULL;
    const bool map = !row && level;
    const float slab = spring_to(&s_slab, slab_target(), 340, 27);
    const float position = spring_to(&s_row, row, SPRING_TEXT);
    const float big = spring_to(&s_map, map, 260, 24);
    const float on_channel = LV_CLAMP(0, 1 - fabsf(position), 1);
    float away;

    draw_slot(SLOT_BARS);
    if (m && m->type == MENU_NUMBER)
        draw_scale(m, slab + TIP);
    else
        draw_map(slab + TIP);

    draw_slot(SLOT_SLAB);
    draw_slab(slab, FLOOR_Y);

    const channel_t *c = channel_count ? &channels[map ? cursor : tuned_index()] : NULL;
    for (int i = 0; i <= menu_topic_count; i++) {
        const float d = i - position, y = row_y(d, &away);
        draw_slot(SLOT_TOPICS + i);
        if (d <= -4 || d >= 4)
            continue;
        const char *name = i ? menu_topics[i - 1].name : c                                      ? c->name
                                                     : g_source_info.source == SOURCE_HDMI_IN   ? "HDMI"
                                                     : g_source_info.source == SOURCE_AV_MODULE ? "Analog"
                                                                                                : "AV in";
        if (opened && i == row)
            name = opened->name;
        const float size = 92 - away * 40 + (i ? 0 : big * 118);
        draw_text(80, y, i ? draw_text_fit(name, size, 370) : size, away < .5f ? DRAW_WHITE : level ? DRAW_DARK
                                                                                                    : DRAW_LIGHT,
                  false, row_alpha(d) * (i == row ? 1 - s_edit.p : 1), "%s", name);
    }

    draw_slot(SLOT_CHANNEL);
    if (c) {
        uint32_t color;
        const char *state = channel_state(c - channels, &color);
        draw_text(1240, BASE_Y, 72, DRAW_WHITE, true, on_channel, "%d", c->freq);
        draw_text(1240, BASE_Y + 84, 52, color, true, map ? on_channel : 0, "%s", state);
    }

    draw_slot(SLOT_ITEMS);
    draw_items(on_channel);
    draw_slot(SLOT_OPTIONS);
    if (current())
        draw_value(current());
    draw_slot(SLOT_STATUS);
    draw_status();
    draw_logo();
}

static void draw_live(void) {
    load_items();
    if (level == 2)
        menu_editor_value(strip, current(), live->lines, repaint);
    else
        menu_editor_list(strip, visible, visible_count, item, live->lines, repaint);
}

bool menu_is_open(void) {
    return g_app_state == APP_STATE_MAINMENU;
}

bool menu_owns_screen(void) {
    return owns_screen;
}

bool menu_takes_keys(void) {
    return owns_screen || live;
}

bool menu_is_live(void) {
    return live != NULL;
}

bool menu_is_at(const void *value) {
    return live && level && current()->value == value;
}

bool menu_is_editing(void) {
    return level == 2;
}

void menu_open_screen(const menu_screen_t *s) {
    screen = s;
    repaint = changed = true;
}

void menu_init(void) {
    draw_accent = menu_colors[g_setting.menu.color];
    battery_init();
    g_battery.offset = g_setting.power.calibration_offset;
    input_actions_apply();
    lvgl_screen_orbit(g_setting.osd.orbit > 0);
}

void menu_release(void) {
    if (!owns_screen)
        return;
    owns_screen = false;
    screen = NULL;
    menu_scan_stop();
    lv_obj_invalidate(lv_scr_act());
}

static void take_screen(void) {
    owns_screen = true;
    leaving = kept = false;
    load_channels();
    if (!keep_place) {
        cursor = tuned_index();
        row = 0, level = 0, opened = NULL;
        for (int i = 0; i < channel_count; i++)
            spring_snap(&s_bar[i], 0);
    }
    keep_place = false;
    spring_snap(&s_open, 0);

    draw_scene();
    for (int i = 0; i < (int)(sizeof(springs) / sizeof(springs[0])); i++)
        spring_snap(springs[i], springs[i]->target);
    repaint = changed = true;
    last_frame = next_frame = now_ms();
}

static void place_strip(void) {
    load_items();
    static bool was_editing = false;
    const bool editing = level == 2;
    const menu_rows_t rows = menu_editor_place(live->lines, editing);
    repaint |= editing != was_editing;
    was_editing = editing;
    if (rows.y == strip.y && rows.h == strip.h && !repaint)
        return;
    strip = rows;
    repaint = true;
    ui_keep_rows(strip.y, strip.y + strip.h);
}

static void start_live(void) {
    app_state_push(live->state);
    draw_background(DRAW_VIDEO);
    opened = live;
    item = 0, level = 1;
    repaint = true;
    place_strip();
    draw_live();
    for (int i = 0; i < (int)(sizeof(springs) / sizeof(springs[0])); i++)
        spring_snap(springs[i], springs[i]->target);
    last_frame = now_ms();
}

static void stop_live(void) {
    ui_keep_rows(0, 0);
    draw_background(0);
    live = NULL;
    opened = NULL;
    item = item_above, level = 1;
    keep_place = true;
    app_switch_to_menu();
}

static void live_frame(float dt) {
    if (osd_move_is_on()) { // only the OSD is shown
        if (strip.h)
            ui_keep_rows(0, 0);
        strip = (menu_rows_t){0, 0};
        return;
    }

    static bool was_scaled = false;
    if (ui_is_scaled() != was_scaled) { // the camera has changed its resolution
        was_scaled = !was_scaled;
        repaint = true;
    }
    place_strip();
    bool go = step(dt) || changed;
    go |= menu_editor_step(dt);
    changed = false;
    if (go || repaint) {
        draw_live();
        draw_commit(repaint, strip.y, strip.y + strip.h);
        repaint = false;
    }
}

static void leave(void) {
    const source_t source = g_source_info.source;
    const char *name = source == SOURCE_HDZERO ? channels[tuned_index()].name : "";
    leaving = keep_place = false;

    // HDZero needs a few seconds
    draw_slot(0);
    draw_text(80, BASE_Y, 210, DRAW_WHITE, false, 1, "%s", name);
    draw_commit(true, 0, DRAW_HEIGHT);
    ui_flip_finish();

    menu_release();
    source_open(source);
    if (live)
        start_live();
}

static void follow_autoscan(void) {
    static int seen = 0;
    if (menu_scan_rounds() == seen)
        return;
    seen = menu_scan_rounds();

    int found = 0, first = 0;
    for (int i = channel_count - 1; i >= 0; i--)
        if (menu_scan_level(channels[i].number) >= .5f)
            found++, first = i;
    if (!found)
        return;

    autoscan = false;
    cursor = first;
    level = 1;
    changed = true;
    if (found == 1) {
        tune(first);
        menu_fly();
    }
}

void menu_frame(void) {
    static int idle = 0;

    if (!owns_screen && !live)
        take_screen();

    const double now = now_ms();
    float dt = LV_CLAMP(1, now - last_frame, 50) / 1000;
    last_frame = now;

    if (!owns_screen) {
        live_frame(dt);
        return;
    }

    // every frame is shown for whole refreshes
    static double shown_until = 0;
    if (!moving || fabs(now - shown_until) > 100)
        shown_until = now - UI_REFRESH_MS;
    const int refreshes = LV_CLAMP(1, lround((now - shown_until) / UI_REFRESH_MS), 6);
    shown_until += refreshes * UI_REFRESH_MS;
    dt = refreshes * UI_REFRESH_MS / 1000;

    if (screen) {
        const bool all = repaint;
        repaint = changed = false;
        moving = screen->frame(moving ? dt : 1.f / FPS, all);
        return;
    }

    menu_scan_run(g_init_done && !row && has_channels() && !leaving);
    if (autoscan)
        follow_autoscan();

    const setting_menu_opening_t opening = g_setting.menu.opening;
    if (leaving && !kept)
        draw_keep();
    kept = leaving;
    if (opening == MENU_OPENING_CLASSIC)
        spring_to(&s_open, leaving, 160, 25);
    else
        spring_snap(&s_open, leaving ? LV_MIN(1, s_open.p + dt * 1000 / OPENING_MS) : 0);
    const bool go = step(moving ? dt : 1.f / FPS) || changed;
    changed = false;

    if (leaving && s_open.p > (opening == MENU_OPENING_CLASSIC ? .8f : .99f)) {
        leave();
        return;
    }
    if (go || moving || repaint || ++idle >= FPS / 10) {
        idle = 0;
        if (leaving && opening == MENU_OPENING_BAR) {
            draw_bar_out(s_open.p);
        } else if (leaving && opening == MENU_OPENING_SPLIT) {
            draw_split_even(s_open.p);
        } else if (leaving) {
            draw_split(s_open.p);
        } else {
            draw_scene();
            draw_commit(repaint, 0, DRAW_HEIGHT);
            repaint = false;
        }
    }
    moving = go || leaving;
}

int menu_frame_wait_us(void) {
    const double now = now_ms();
    next_frame += 1000. / FPS;
    if (next_frame < now)
        next_frame = now + 1;
    next_frame = LV_MIN(next_frame, now + 1000. / FPS); // not every call is followed by a wait
    return (next_frame - now) * 1000;
}

void menu_show_channels(void) {
    row = 0, opened = NULL;
    load_channels();
    cursor = tuned_index();
    level = has_channels();
}

void menu_fly(void) {
    leaving = true;
}

void menu_autoscan(void) {
    autoscan = true;
}

static void open_list(void) {
    item = g_setting.menu.remember_place ? last_item[row] : 0;
    load_items();
    spring_snap(&s_item, item);
}

static void turn(int d, bool fast) {
    const menu_item_t *m = current();

    if (!level) {
        row = LV_CLAMP(0, row + d, menu_topic_count);
        open_list();
    } else if (!row) {
        cursor = LV_CLAMP(0, cursor + d * (fast && channel_count > 12 ? 2 : 1), channel_count - 1);
    } else if (level == 1) {
        item = LV_CLAMP(0, item + d, visible_count - 1);
        if (!opened)
            last_item[row] = item;
    } else {
        const int steps = m->type == MENU_NUMBER ? item_steps(m) : 0;
        menu_item_set(m, menu_item_turn(m, d * (!fast ? 1 : steps > 200 ? 20
                                                        : steps > 80    ? 8
                                                        : steps > 20    ? 4
                                                                        : 1)));
    }
    if (level < 2 && current())
        spring_snap(&s_value, menu_item_get(current()));
}

static void edit(void) {
    const menu_item_t *m = current();
    value_before = menu_item_get(m);
    level = 2;
    if (m->set)
        m->set(value_before);
    spring_snap(&s_value, value_before);
}

static void back(void);

static void press(void) {
    const menu_item_t *m = current();

    if (!row) {
        if (level)
            tune(cursor);
        if (level || !has_channels())
            menu_fly();
        level = has_channels();
        return;
    }
    if (!level) {
        level = 1;
        return;
    }
    if (level == 2) {
        menu_item_save(m);
        level = 1;
        return;
    }
    if (m == &back_item) {
        back();
        return;
    }

    switch (m->type) {
    case MENU_ACTION:
        if (m->confirm) {
            edit();
        } else if (m->run) {
            keep_place = true;
            m->run();
        }
        break;
    case MENU_LIST:
        item_above = item;
        opened = m;
        item = 0;
        load_items();
        spring_snap(&s_item, 0);
        break;
    case MENU_LIVE:
        item_above = item;
        live = m;
        menu_fly();
        break;
    case MENU_CHOICE:
        if (menu_item_options(m)[0] && !menu_item_options(m)[1])
            break;
        if (!m->choices && !m->options[2]) {
            menu_item_set(m, !menu_item_get(m));
            menu_item_save(m);
            break;
        }
        // fall through
    case MENU_NUMBER:
        edit();
        break;
    }
}

static void back(void) {
    if (level == 2)
        menu_item_set(current(), value_before);
    if (live && level == 1) {
        stop_live();
    } else if (opened && level == 1) {
        opened = NULL;
        item = item_above;
        load_items();
        spring_snap(&s_item, item);
    } else if (level) {
        if (!row)
            cursor = tuned_index();
        else if (!g_setting.menu.remember_place || current() == &back_item)
            last_item[row] = 0, open_list();
        level--;
    } else if (row) {
        row = 0;
    } else {
        menu_fly();
    }
}

// the next picture already moves, instead of the one after it
static void start_moving(void) {
    load_items();
    s_row.target = row;
    s_item.target = item;
    s_slab.target = slab_target();
    if (current())
        s_value.target = menu_item_get(current());
}

static void handle_key(menu_key_t key) {
    static double last_turn = 0;

    if (!menu_takes_keys() || leaving)
        return;
    if (osd_move_is_on()) {
        osd_move_key(key);
        return;
    }
    if (key == MENU_KEY_HOLD && g_setting.menu.hold_goes_back)
        key = MENU_KEY_BACK;
    if (screen) {
        screen->key(key);
        changed = true;
        return;
    }
    autoscan = false;
    changed = true;

    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV: {
        const double now = now_ms();
        turn(key == MENU_KEY_NEXT ? 1 : -1, now - last_turn < 45);
        last_turn = now;
        break;
    }
    case MENU_KEY_PRESS:
        press();
        break;
    case MENU_KEY_BACK:
        back();
        break;
    case MENU_KEY_HOLD:
        if (level == 2) {
            menu_item_save(current());
            if (screen) {
                level = 1;
                break;
            }
        }
        if (live) {
            level = 1;
            back();
            break;
        }
        if (!row && level)
            tune(cursor);
        menu_fly();
        break;
    }
}

void menu_key(menu_key_t key) {
    handle_key(key);
    if (menu_takes_keys() && !leaving && !screen)
        start_moving();
}
