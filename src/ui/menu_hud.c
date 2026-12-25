#include "ui/menu_hud.h"

#ifdef HDZBOXPRO

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "ui/menu_draw.h"

#define BLACK      0x010101
#define VIDEO      0xFF7F7F7F // the video is visible here
#define FRONT_SIZE 46
#define TEXT_SIZE  38
#define GAP        28 // between two items
#define PAD        20 // from the text to a cut
#define CUT        20 // widest part of a cut
#define SLIVER     9  // black line between two red parts
#define BAR_STEP   11
#define MARGIN     8
#define EDGE       140 // closer to the screen edge than this, the strip starts there

typedef struct {
    float x, end;
} part_t;

hud_item_t *menu_hud_item(hud_t *hud, uint32_t color, const char *fmt, ...) {
    static hud_item_t dummy;
    if (hud->count == HUD_ITEMS)
        return &dummy;
    hud_item_t *i = &hud->items[hud->count++];
    va_list args;
    va_start(args, fmt);
    vsnprintf(i->text, sizeof(i->text), fmt, args);
    va_end(args);
    i->color = color;
    return i;
}

void menu_hud_warning(hud_t *hud, const char *fmt, ...) {
    if (hud->warning_count == 3)
        return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(hud->warnings[hud->warning_count++], sizeof(hud->warnings[0]), fmt, args);
    va_end(args);
}

static float room(const char *text, float size, bool changing) {
    char t[32];
    int i = 0;
    for (; text[i] && i < 31; i++)
        t[i] = changing && text[i] >= '0' && text[i] <= '9' ? '0' : text[i];
    t[i] = 0;
    return draw_text_width(t, 40) * size / 40;
}

hud_area_t menu_hud_draw(uint32_t *pixels, const hud_t *hud) {
    float item_x[HUD_ITEMS], end = 0;
    part_t front = {0}, warning[3];
    bool any = false;

    if (hud->front[0]) {
        front.end = end = room(hud->front, FRONT_SIZE, false) + PAD;
        any = true;
    }
    for (int i = 0; i < hud->count; i++) {
        const hud_item_t *item = &hud->items[i];
        end += i ? GAP : any ? CUT + PAD / 2
                             : 0;
        item_x[i] = end;
        end += room(item->text, TEXT_SIZE, item->changing) + (item->bars ? 8 + item->bars * BAR_STEP : 0);
    }
    if (hud->count) {
        end += PAD;
        any = true;
    }
    for (int i = 0; i < hud->warning_count; i++) {
        const bool after_red = any && (i || !hud->count);
        warning[i].x = end + (after_red ? SLIVER : 0);
        end = warning[i].x + (any ? CUT + PAD / 2 : 0) + room(hud->warnings[i], TEXT_SIZE, false) + PAD;
        warning[i].end = end;
        any = true;
    }
    if (!any)
        return (hud_area_t){0};

    // no room on the right: move to the left, then get smaller
    const float s = fminf(hud->scale, (MENU_HUD_W - 2 * MARGIN) / (end + CUT));
    const int start = LV_CLAMP(MARGIN, hud->x, MENU_HUD_W - MARGIN - (int)ceilf((end + CUT) * s));
    const bool at_edge = start < EDGE;
    const int h = (int)lroundf(MENU_HUD_H * s), left = at_edge ? 0 : start - (int)((PAD + CUT) * s);
    const float base = h * .5f + TEXT_SIZE * s * .35f;
#define X(at) (start + (at) * s)

    draw_slot(0);
    if (hud->count || hud->warning_count)
        draw_cut(left, X(end), 0, h, !at_edge, BLACK);
    if (hud->front[0]) {
        draw_cut(left, X(front.end), 0, h, !at_edge, DRAW_RED);
        draw_text(X(0), h * .5f + FRONT_SIZE * s * .35f, FRONT_SIZE * s, DRAW_WHITE, false, 1, "%s", hud->front);
    }
    for (int i = 0; i < hud->warning_count; i++) {
        const bool first = !i && !hud->front[0] && !hud->count;
        draw_cut(first ? left : X(warning[i].x), X(warning[i].end), 0, h, !first || !at_edge, DRAW_RED);
        draw_text(X(warning[i].x + (first ? 0 : CUT + PAD / 2)), base, TEXT_SIZE * s, DRAW_WHITE, false, 1, "%s", hud->warnings[i]);
    }
    for (int i = 0; i < hud->count; i++) {
        const hud_item_t *item = &hud->items[i];
        draw_text(X(item_x[i]), base, TEXT_SIZE * s, item->color, false, 1, "%s", item->text);
        const float bars = item_x[i] + room(item->text, TEXT_SIZE, item->changing) + 8;
        for (int k = 0; k < item->bars; k++) {
            const float mid = X(bars + (k + .5f) * BAR_STEP), full = TEXT_SIZE * .7f * s;
            draw_bar(mid, base - full, base, 7 * s, DRAW_DARK);
            if (item->level[k] > 0)
                draw_bar(mid, base - full * fminf(item->level[k], 5) / 5, base, 7 * s, DRAW_WHITE);
        }
    }

    const int right = (int)ceilf(X(end) + CUT * s) + 1;
    const hud_area_t area = {left, (right < MENU_HUD_W ? right : MENU_HUD_W) - left, h};
    draw_to(pixels, area.x, 0, area.w, h, 0);
    for (int i = 0; i < area.w * h; i++)
        if (!(pixels[i] & 0xFFFFFF))
            pixels[i] = VIDEO;
    return area;
}

#endif
