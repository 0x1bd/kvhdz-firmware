#include "ui/menu_editor.h"

#include <math.h>

#include "core/osd_row.h"
#include "ui/menu_draw.h"
#include "ui/menu_hud.h"
#include "ui/menu_spring.h"

#define SIZE     40
#define LINE_H   46
#define VALUE_H  96
#define GAP      36
#define TRACK_W  240
#define DIMMED   0xA0A0A0
#define SCREEN_W 1280
#define OTHER    (lines > 3 ? 0xC0C0C0 : DIMMED)

static spring_t mark_x, mark_y, mark_w;

menu_rows_t menu_editor_place(int lines, bool editing) {
    const int h = editing ? VALUE_H : (lines * LINE_H + 47) / 24 * 24;
    const int places[] = {(lines > 3 ? 528 : 600) - h, 192, DRAW_HEIGHT - h, 0}; // most drones show something below
    int best = 0;
    for (int i = 1; i < 4; i++)
        if (osd_row_count(places[i], h) < osd_row_count(places[best], h))
            best = i;
    return (menu_rows_t){places[best], h};
}

bool menu_editor_step(float dt) {
    bool go = spring_step(&mark_x, .1f, dt);
    go |= spring_step(&mark_y, .1f, dt);
    go |= spring_step(&mark_w, .1f, dt);
    return go;
}

static void draw_line(float x, float base, float w, bool snap) {
    spring_to(&mark_x, x, SPRING_TEXT);
    spring_to(&mark_y, base, SPRING_TEXT);
    spring_to(&mark_w, w, SPRING_TEXT);
    if (snap) {
        spring_snap(&mark_x, x);
        spring_snap(&mark_y, base);
        spring_snap(&mark_w, w);
    }
    const float left = mark_x.p, top = mark_y.p + 7, width = mark_w.p;
    draw_bar(left + width / 2, top - 2, top + 6, width + 4, 0);
    draw_bar(left + width / 2, top, top + 4, width < 1 ? 0 : width, width < 1 ? 0 : menu_hud_mark());
}

static bool is_switch(const menu_item_t *m) {
    return m->type == MENU_CHOICE && m->is_bool;
}

static int column_width(const menu_item_t *const *items, int count) {
    int widest = 0;
    for (int i = 0; i < count; i++) {
        const char *const *options = items[i]->type == MENU_CHOICE ? menu_item_options(items[i]) : NULL;
        int value = items[i]->type == MENU_NUMBER ? draw_text_width("0000", SIZE) : 0;
        for (int k = 0; options && options[k]; k++)
            value = fmaxf(value, draw_text_width(options[k], SIZE));
        widest = fmaxf(widest, draw_text_width(items[i]->name, SIZE) + (value ? 20 + value : 0));
    }
    return widest;
}

void menu_editor_list(menu_rows_t rows, const menu_item_t *const *items, int count, int selected, int lines, bool snap) {
    const int columns = (count + lines - 1) / lines, space = lines > 3 ? 44 : 75;
    int x[MENU_LIST_MAX + 1], w[MENU_LIST_MAX + 1], all = -space;
    for (int i = 0; i < columns; i++) {
        const int first = i * lines, rest = count - first;
        w[i] = lines > 3 ? column_width(&items[first], rest < lines ? rest : lines) : 260;
        all += w[i] + space;
    }
    for (int i = 0, at = (SCREEN_W - all) / 2; i < columns; at += w[i++] + space)
        x[i] = at;

    const int column = selected / lines, mark = rows.y + 38 + selected % lines * LINE_H;
    draw_slot(0);
    draw_line(x[column], mark, draw_text_width(items[selected]->name, SIZE), snap);

    for (int i = 0; i < count; i++) {
        const menu_item_t *m = items[i];
        const int c = i / lines, base = rows.y + 38 + i % lines * LINE_H;
        const bool on = is_switch(m) && menu_item_get(m);
        char text[48];
        menu_item_text(m, menu_item_get(m), text, sizeof(text));
        draw_slot(2 + i * 10);
        draw_text_outlined(x[c], base, SIZE, DRAW_WHITE, false, m->name);
        draw_slot(7 + i * 10);
        if (text[0] && !m->confirm)
            draw_text_outlined(x[c] + w[c], base, SIZE, on ? DRAW_WHITE : OTHER, true, text);
    }
}

static void draw_number(int y, const menu_item_t *m, bool snap) {
    const int base = y + 60, value = menu_item_get(m), name_w = draw_text_width(m->name, SIZE);
    char text[48];
    menu_item_text(m, m->max, text, sizeof(text));
    const int x = (SCREEN_W - name_w - TRACK_W - draw_text_width(text, SIZE) - 2 * GAP) / 2, track = x + name_w + GAP;
    menu_item_text(m, value, text, sizeof(text));

    draw_slot(0);
    draw_box(track - 2, base - 18, TRACK_W + 4, 8, 0);
    draw_box(track, base - 16, TRACK_W, 4, DIMMED);
    draw_line(track, base - 23, (float)TRACK_W * (value - m->min) / (m->max - m->min), snap);
    draw_text_outlined(x, base, SIZE, DRAW_WHITE, false, m->name);
    draw_text_outlined(track + TRACK_W + GAP, base, SIZE, DRAW_WHITE, false, text);
}

static void draw_options(int y, const menu_item_t *m, int lines, bool snap) {
    const char *const *options = menu_item_options(m);
    const int value = menu_item_get(m), base = y + 60, name = draw_text_width(m->name, SIZE);
    int w = name, before = 0;
    for (int i = 0; options[i]; i++) {
        w += GAP + draw_text_width(options[i], SIZE);
        if (i < value)
            before = w - name;
    }

    int x = (SCREEN_W - w) / 2;
    draw_slot(0);
    draw_line(x + name + before + GAP, base, draw_text_width(options[value], SIZE), snap);
    draw_slot(2);
    draw_text_outlined(x, base, SIZE, OTHER, false, m->name);
    x += name + GAP;
    for (int i = 0; options[i]; i++) {
        draw_slot(7 + i * 5);
        draw_text_outlined(x, base, SIZE, i == value ? DRAW_WHITE : OTHER, false, options[i]);
        x += draw_text_width(options[i], SIZE) + GAP;
    }
}

void menu_editor_value(menu_rows_t rows, const menu_item_t *m, int lines, bool snap) {
    if (m->type == MENU_NUMBER)
        draw_number(rows.y, m, snap);
    else
        draw_options(rows.y, m, lines, snap);
}
