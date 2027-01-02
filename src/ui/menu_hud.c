#include "ui/menu_hud.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "core/settings.h"
#include "ui/menu_colors.h"
#include "ui/menu_draw.h"

#define BLACK     0xFF010101
#define VIDEO     (0xFF000000 | DRAW_VIDEO)
#define TEXT_SIZE 40
#define CAPITAL   28 // height of a capital letter
#define DOT       18
#define BAR_W     7
#define BAR_STEP  11
#define SIGNAL    5 // bars
#define METER     110
#define OUTLINE   2
#define TRACKER   240
#define ARROW     18 // the drone
#define TRACKED   90 // degrees to each side

uint32_t menu_hud_mark(void) {
    return g_setting.osd.color ? osd_colors[g_setting.osd.color] : 0xFF2828; // white is too close to the text
}

hud_item_t *menu_hud_item(hud_t *hud, int element, hud_kind_t kind, uint32_t color, const char *fmt, ...) {
    static hud_item_t dummy;
    hud_item_t *i = hud->count < HUD_ITEMS ? &hud->items[hud->count++] : &dummy;
    va_list args;
    va_start(args, fmt);
    vsnprintf(i->text, sizeof(i->text), fmt, args);
    va_end(args);
    i->element = element;
    i->kind = kind;
    i->color = color;
    return i;
}

static float item_width(const hud_item_t *item) {
    if (item->kind == HUD_SIGNAL)
        return SIGNAL * BAR_STEP;
    if (item->kind == HUD_METER)
        return METER;
    if (item->kind == HUD_TRACKER)
        return TRACKER;
    if (item->kind == HUD_ANTENNAS)
        return item->bars * BAR_STEP;

    char t[sizeof(item->text)];
    int i = 0;
    for (; item->text[i]; i++)
        t[i] = item->changing && item->text[i] >= '0' && item->text[i] <= '9' ? '0' : item->text[i];
    t[i] = 0;
    return draw_text_width(t, TEXT_SIZE) + (item->kind == HUD_RECORDING ? DOT + 8 : 0);
}

static void draw_hud_item(const hud_item_t *item, float x, float base, float s) {
    const float high = CAPITAL * s;
    // the empty part has the color too, or a weak signal would hardly show it
    const bool colored = (item->color & 0xFF) != (item->color >> 16 & 0xFF);
    const uint32_t empty = colored ? item->color >> 1 & 0x7F7F7F : DRAW_GRAY;
    if (item->kind == HUD_SIGNAL || item->kind == HUD_ANTENNAS) {
        const bool rising = item->kind == HUD_SIGNAL;
        for (int i = 0; i < (rising ? SIGNAL : item->bars); i++) {
            const float mid = x + (i * BAR_STEP + BAR_W / 2.f) * s;
            const float full = rising ? high * (i + 1) / SIGNAL : high;
            const float filled = rising ? (item->level[0] > i ? full : 0) : high * LV_CLAMP(0, item->level[i], 5) / 5;
            draw_bar(mid, base - full, base, BAR_W * s, empty);
            draw_bar(mid, base - filled, base, BAR_W * s, item->color);
        }
        return;
    }
    if (item->kind == HUD_METER) {
        const int w = lroundf(METER * s), h = lroundf(16 * s), left = lroundf(x), top = lroundf(base - (high + h) / 2);
        draw_box(left, top, w, h, empty);
        draw_box(left, top, w * item->level[0] / 100, h, item->color);
        return;
    }
    if (item->kind == HUD_TRACKER) {
        const float mid = x + TRACKER / 2.f * s, y = base - high / 2, edge = (TRACKER - ARROW) / 2.f;
        const int angle = item->level[0], side = angle < 0 ? -1 : 1;
        draw_box(lroundf(x), lroundf(y - 2 * s), lroundf(TRACKER * s), LV_MAX(2, lroundf(4 * s)), empty);
        for (int i = -1; i <= 1; i += 2) // where the antennas point
            draw_bar(mid + i * 24 * s, base - high, base, 5 * s, item->color);
        if (LV_ABS(angle) <= TRACKED) {
            draw_bar(mid + angle * edge / TRACKED * s, y - ARROW / 2.f * s, y + ARROW / 2.f * s, ARROW * s, item->color);
            return;
        }
        const float tip = mid + side * TRACKER / 2.f * s;
        for (int i = 0; i < 5; i++)
            draw_bar(tip - side * (i * 4 + 2) * s, y - (i * 3 + 2) * s, y + (i * 3 + 2) * s, 5 * s, item->color);
        return;
    }
    if (item->kind == HUD_RECORDING) {
        const float mid = base - high / 2;
        draw_bar(x + DOT / 2.f * s, mid - DOT / 2.f * s, mid + DOT / 2.f * s, DOT * s, 0xFF2828);
        x += (DOT + 8) * s;
    }
    draw_text(x, base, TEXT_SIZE * s, item->color, false, 1, "%s", item->text);
}

static bool is_ink(uint32_t pixel) {
    return (pixel & 0xFF) > 64 || (pixel >> 8 & 0xFF) > 64 || (pixel >> 16 & 0xFF) > 64;
}

void menu_hud_outline(uint32_t *pixels, int w, int h) {
    static uint8_t dark[MENU_HUD_W * MENU_HUD_H];
    memset(dark, 0, w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (!is_ink(pixels[y * w + x]))
                continue;
            for (int j = LV_MAX(0, y - OUTLINE); j <= LV_MIN(h - 1, y + OUTLINE); j++) {
                const int r = LV_ABS(j - y) == OUTLINE ? OUTLINE - 1 : OUTLINE;
                const int from = LV_MAX(0, x - r), to = LV_MIN(w - 1, x + r);
                memset(&dark[j * w + from], 1, to - from + 1);
            }
        }
    for (int i = 0; i < w * h; i++) {
        if (!dark[i])
            pixels[i] = VIDEO;
        else if (!(pixels[i] & 0xFFFFFF))
            pixels[i] = BLACK;
    }
}

int menu_hud_width(const hud_item_t *item, float scale) {
    return (int)ceilf(item_width(item) * scale) + 2 * MENU_HUD_MARGIN;
}

int menu_hud_height(float scale) {
    return (int)lroundf(MENU_HUD_H * scale);
}

void menu_hud_draw(uint32_t *pixels, const hud_item_t *item, float scale) {
    const int w = menu_hud_width(item, scale), h = menu_hud_height(scale);
    const float base = roundf((h + CAPITAL * scale) / 2);

    draw_slot(0);
    draw_hud_item(item, MENU_HUD_MARGIN, base, scale);
    if (item->marked)
        draw_box(MENU_HUD_MARGIN, lroundf(base + 4 * scale), lroundf(item_width(item) * scale), lroundf(4 * scale), menu_hud_mark());
    draw_to(pixels, 0, 0, w, h, 0);
    menu_hud_outline(pixels, w, h);
    for (int i = 0; i < w * h; i++)
        if (pixels[i] == VIDEO)
            pixels[i] = 0;
}
