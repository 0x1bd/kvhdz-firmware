#include "ui/menu_view.h"

#ifdef HDZBOXPRO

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
#include "core/osd.h"
#include "core/settings.h"
#include "ui/menu_draw.h"
#include "ui/menu_items.h"
#include "ui/menu_scan.h"
#include "ui/page_common.h"
#include "ui/page_scannow.h"
#include "ui/page_source.h"
#include "util/sdcard.h"

#define FPS          90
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
#define MAX_VISIBLE  16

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

typedef struct {
    float p, v, target, stiffness, damping;
} spring_t;

static channel_t channels[MAX_CHANNELS];
static int channel_count = 0;
static int cursor = 0;

static const menu_item_t *visible[MAX_VISIBLE];
static int visible_count = 0;

// row 0 is the channel, the others are menu_topics
static int row = 0, item = 0, level = 1;
static int last_item[MAX_VISIBLE];
static int value_before = 0;

static spring_t s_slab, s_row, s_item, s_value, s_map, s_open, s_bar[MAX_CHANNELS];
static spring_t *const springs[] = {&s_slab, &s_row, &s_item, &s_value, &s_map, &s_open};

static bool owns_screen = false, repaint = false, changed = false, moving = false;
static bool leaving = false, keep_place = false, autoscan = false;
static double last_frame = 0, next_frame = 0;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

///////////////////////////////////////////////////////////////////////////////
// channels

static bool has_channels(void) {
    return g_source_info.source == SOURCE_HDZERO || g_source_info.source == SOURCE_AV_MODULE;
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
    static int last_source = -1, last_band = -1;
    const int source = g_source_info.source, band = g_setting.source.hdzero_band;

    if (source == last_source && band == last_band)
        return;
    last_source = source, last_band = band;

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
        return "yours";
    if (v < 0)
        return "";
    if (v > .6f) {
        *color = DRAW_RED;
        return "taken";
    }
    return v > .3f ? "busy" : "free";
}

///////////////////////////////////////////////////////////////////////////////
// movement

static float to(spring_t *s, float target, float stiffness, float damping) {
    s->target = target, s->stiffness = stiffness, s->damping = damping;
    return s->p;
}

static void snap(spring_t *s, float value) {
    s->p = s->target = value;
    s->v = 0;
}

static bool advance(spring_t *s, float eps, float dt) {
    for (int k = 0; k < 4; k++) {
        s->v += ((s->target - s->p) * s->stiffness - s->v * s->damping) * dt / 4;
        s->p += s->v * dt / 4;
    }
    if (fabsf(s->target - s->p) >= eps || fabsf(s->v) >= eps * 10)
        return true;
    snap(s, s->target);
    return false;
}

static bool step(float dt) {
    bool go = false;
    for (int i = 0; i < (int)(sizeof(springs) / sizeof(springs[0])); i++)
        go |= advance(springs[i], springs[i] == &s_slab ? .1f : .002f, dt);
    for (int i = 0; i < channel_count; i++)
        go |= advance(&s_bar[i], .1f, dt);
    return go;
}

///////////////////////////////////////////////////////////////////////////////
// drawing

static const menu_item_t *current(void) {
    return row && visible_count ? visible[item] : NULL;
}

static void load_items(void) {
    visible_count = 0;
    if (row) {
        const menu_topic_t *t = &menu_topics[row - 1];
        for (int i = 0; i < t->count && visible_count < MAX_VISIBLE; i++)
            if (menu_item_shown(&t->items[i]))
                visible[visible_count++] = &t->items[i];
    }
    item = LV_CLAMP(0, item, LV_MAX(0, visible_count - 1));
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
    return LV_CLAMP(0, 2 * (d + 4), 1);
}

static int item_steps(const menu_item_t *m) {
    return (m->max - m->min) / m->step;
}

static float scale_x(const menu_item_t *m, int value) {
    return SCALE_X + (float)SCALE_WIDTH * (value - m->min) / (m->max - m->min);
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

    int widest = 0;
    for (int i = 0; i < MENU_MAX_OPTIONS && m->options[i]; i++)
        widest = LV_MAX(widest, draw_text_width(m->options[i], 92));
    return LV_MIN(880, 1240 - 70 - widest);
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
        const float h = to(&s_bar[i], row ? 0 : height, stiffness, 1.5f * sqrtf(stiffness));
        const uint32_t color = i == tuned ? DRAW_WHITE : v > .3f ? DRAW_LIGHT
                                                                 : DRAW_TICK;

        draw_bar(x, FLOOR_Y - 7 - LV_MAX(0, h), h < 1 ? FLOOR_Y - 7 : FLOOR_Y - 7 + at * 19, thick + at * 5, draw_mix(color, DRAW_RED, at));
    }
}

static void draw_scale(const menu_item_t *m, float tip) {
    const int ticks = LV_MIN(item_steps(m), MAX_TICKS);
    for (int i = 0; i <= ticks; i++) {
        const float x = SCALE_X + (float)SCALE_WIDTH * i / ticks;
        draw_bar(x, FLOOR_Y - 23 - hump(x - tip, 70) * 26, FLOOR_Y - 7, ticks > 40 ? 3.5f : 8, DRAW_TICK);
    }
    draw_bar(scale_x(m, value_before), FLOOR_Y - 85, FLOOR_Y - 7, ticks > 40 ? 3.5f : 8, DRAW_WHITE);
    draw_bar(tip, FLOOR_Y - 112, FLOOR_Y + 12, 14, DRAW_RED);
}

static void draw_items(float hidden) {
    const menu_item_t *open = level == 2 ? current() : NULL;
    const float position = to(&s_item, item, 380, 30);
    char text[40];

    for (int i = 0; i < visible_count; i++) {
        const menu_item_t *m = visible[i];
        const float d = i - (level ? position : 0);
        float away, y = row_y(d, &away);
        if (d <= -4 || d >= 4 || (open && open->type == MENU_NUMBER && i < item))
            continue;
        if (!level)
            away = i ? 1 : 0, y -= i ? 0 : 8;

        const bool on = away < .5f;
        const float size = level ? 72 - away * 20 : 52, alpha = row_alpha(d) * (1 - hidden);
        draw_text(520, y, size, on ? DRAW_WHITE : open ? DRAW_DARK
                                                       : DRAW_LIGHT,
                  false, alpha * (level || on ? 1 : .75f), "%s", m->name);
        if (!open) {
            menu_item_text(m, menu_item_get(m), text, sizeof(text));
            draw_text(1240, y, size, on ? DRAW_WHITE : DRAW_GRAY, true, alpha, "%s", text);
        }
    }
}

static void draw_options(void) {
    const menu_item_t *m = level == 2 ? current() : NULL;
    const bool number = m && m->type == MENU_NUMBER;
    const float value = to(&s_value, current() ? menu_item_get(current()) : 0, number ? 600 : 380, number ? 40 : 30);
    char text[40];

    if (!m)
        return;
    if (number) {
        menu_item_text(m, (int)lroundf(value / m->step) * m->step, text, sizeof(text));
        draw_text(1240, BASE_Y + (m->text ? 8 : 20), m->text ? 92 : 120, DRAW_WHITE, true, 1, "%s", text);
        return;
    }
    for (int i = 0; i < MENU_MAX_OPTIONS && m->options[i]; i++) {
        float away;
        const float y = row_y(i - value, &away);
        draw_text(1240, y, 92 - away * 40, away < .5f ? DRAW_WHITE : DRAW_LIGHT, true, row_alpha(i - value), "%s", m->options[i]);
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
    if (full || !g_sdcard_enable)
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
    const float slab = to(&s_slab, slab_target(), 340, 27);
    const float position = to(&s_row, row, 380, 30);
    const float big = to(&s_map, map, 260, 24);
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
        const char *name = i ? menu_topics[i - 1].name : c                                    ? c->name
                                                     : g_source_info.source == SOURCE_HDMI_IN ? "HDMI"
                                                                                              : "AV in";
        draw_text(80, y, 92 - away * 40 + (i ? 0 : big * 118), away < .5f ? DRAW_WHITE : level ? DRAW_DARK
                                                                                               : DRAW_LIGHT,
                  false, row_alpha(d), "%s", name);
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
    draw_options();
    draw_slot(SLOT_STATUS);
    draw_status();
}

///////////////////////////////////////////////////////////////////////////////
// screen

bool menu_is_open(void) {
    return g_app_state == APP_STATE_MAINMENU;
}

bool menu_owns_screen(void) {
    return owns_screen;
}

void menu_release(void) {
    if (!owns_screen)
        return;
    owns_screen = false;
    menu_scan_stop();
    lv_obj_invalidate(lv_scr_act());
}

static void take_screen(void) {
    owns_screen = true;
    leaving = false;
    load_channels();
    if (!keep_place) {
        cursor = tuned_index();
        row = 0, level = has_channels();
        for (int i = 0; i < channel_count; i++)
            snap(&s_bar[i], 0);
    }
    keep_place = false;
    snap(&s_open, 0);

    draw_scene();
    for (int i = 0; i < (int)(sizeof(springs) / sizeof(springs[0])); i++)
        snap(springs[i], springs[i]->target);
    repaint = changed = true;
    last_frame = next_frame = now_ms();
}

static void leave(void) {
    const source_t source = g_source_info.source;
    keep_place = false;
    menu_release();
    source_open(source);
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
    changed = true;
    if (found == 1) {
        tune(first);
        menu_fly();
    }
}

void menu_frame(void) {
    static int idle = 0;

    if (!owns_screen)
        take_screen();

    const double now = now_ms();
    const float dt = LV_CLAMP(1, now - last_frame, 50) / 1000;
    last_frame = now;

    menu_scan_run(g_init_done && !row && has_channels() && !leaving);
    if (autoscan)
        follow_autoscan();

    const float open = to(&s_open, leaving, 160, 25);
    const bool go = step(moving ? dt : 1.f / FPS) || changed;
    changed = false;

    if (leaving && open > .8f) {
        leave();
        return;
    }
    if (go || moving || repaint || ++idle >= FPS / 10) {
        idle = 0;
        if (leaving) {
            draw_split(s_open.p);
        } else {
            draw_scene();
            draw_commit(repaint);
            repaint = false;
        }
    }
    moving = go;
}

int menu_frame_wait_us(void) {
    const double now = now_ms();
    next_frame += 1000. / FPS;
    if (next_frame < now)
        next_frame = now + 1;
    return (next_frame - now) * 1000;
}

///////////////////////////////////////////////////////////////////////////////
// input

void menu_show_channels(void) {
    row = 0;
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

static void turn(int d, bool fast) {
    const menu_item_t *m = current();

    if (!level) {
        row = LV_CLAMP(0, row + d, menu_topic_count);
        item = last_item[row];
        load_items();
        snap(&s_item, item);
    } else if (!row) {
        cursor = LV_CLAMP(0, cursor + d * (fast && channel_count > 12 ? 2 : 1), channel_count - 1);
    } else if (level == 1) {
        last_item[row] = item = LV_CLAMP(0, item + d, visible_count - 1);
    } else {
        const int steps = m->type == MENU_NUMBER ? item_steps(m) : 0;
        menu_item_set(m, menu_item_turn(m, d * (!fast ? 1 : steps > 200 ? 20
                                                        : steps > 80    ? 8
                                                        : steps > 20    ? 4
                                                                        : 1)));
    }
    if (level < 2 && current())
        snap(&s_value, menu_item_get(current()));
}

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

    switch (m->type) {
    case MENU_ACTION:
        keep_place = true;
        m->run();
        break;
    case MENU_PAGE:
        menu_release();
        keep_place = true;
        main_menu_open_page(m->page);
        break;
    case MENU_CHOICE:
        if (!m->options[2]) {
            menu_item_set(m, !menu_item_get(m));
            menu_item_save(m);
            break;
        }
        // fall through
    case MENU_NUMBER:
        value_before = menu_item_get(m);
        level = 2;
        break;
    }
}

static void back(void) {
    if (level == 2)
        menu_item_set(current(), value_before);
    if (level) {
        if (!row)
            cursor = tuned_index();
        level--;
    } else {
        menu_show_channels();
    }
}

void menu_key(menu_key_t key) {
    static double last_turn = 0;

    if (!owns_screen || leaving)
        return;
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
        if (level == 2)
            menu_item_save(current());
        if (!row && level)
            tune(cursor);
        menu_fly();
        break;
    }
}

#endif
