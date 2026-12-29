#include "ui/menu_screen.h"

#include <stdio.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "ui/menu_draw.h"
#include "ui/menu_spring.h"

#define COLUMNS 13
#define COLUMN  88
#define LEFT    112
#define TOP     370
#define ROW     88
#define BOX_W   76
#define BOX_H   80
#define TEXT_Y  220
#define FAST_MS 45

static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._";
static const char *const words[] = {"Space", "Delete", "Done"};
enum { SPACE = sizeof(letters) - 1,
       DELETE,
       DONE,
       KEYS };

static menu_keyboard_t keyboard;
static char text[32];
static int selected;
static spring_t s_x, s_y, s_w, s_caret;

typedef struct {
    float mid, base, w;
} place_t;

static place_t place(int i) {
    if (i < SPACE)
        return (place_t){LEFT + i % COLUMNS * COLUMN, TOP + i / COLUMNS * ROW, BOX_W};
    float x = LEFT - BOX_W / 2;
    for (int k = SPACE; k < i; k++)
        x += draw_text_width(words[k - SPACE], 64) + 60;
    const float w = draw_text_width(words[i - SPACE], 64) + 44;
    return (place_t){x + w / 2, TOP + 3 * ROW + 12, w};
}

static bool step(float dt) {
    const place_t p = place(selected);
    spring_to(&s_x, p.mid, SPRING_TEXT);
    spring_to(&s_y, p.base, SPRING_TEXT);
    spring_to(&s_w, p.w, SPRING_TEXT);
    spring_to(&s_caret, 80 + draw_text_width(text, 92) + (text[0] ? 14 : 0), SPRING_TEXT);
    bool go = spring_step(&s_x, .3f, dt);
    go |= spring_step(&s_y, .3f, dt);
    go |= spring_step(&s_w, .3f, dt);
    go |= spring_step(&s_caret, .3f, dt);
    return go;
}

static bool frame(float dt, bool repaint) {
    const bool go = step(dt);

    draw_slot(0);
    draw_logo();
    draw_box(lroundf(s_x.p - s_w.p / 2), lroundf(s_y.p) - 62, lroundf(s_w.p), BOX_H, draw_accent);
    draw_box(lroundf(s_caret.p), TEXT_Y - 74, 8, 82, draw_accent);
    draw_text(80, TEXT_Y, 92, text[0] ? DRAW_WHITE : DRAW_DARK, false, 1, "%s", text);
    draw_text(120, TEXT_Y, 92, DRAW_DARK, false, 1, "%s", text[0] ? "" : keyboard.title);
    for (int i = 0; i < KEYS; i++) {
        const place_t p = place(i);
        const char letter[] = {letters[LV_MIN(i, SPACE)], 0};
        const char *name = i < SPACE ? letter : words[i - SPACE];
        const float away = LV_CLAMP(0, (fabsf(p.mid - s_x.p) + fabsf(p.base - s_y.p)) / COLUMN, 1);
        const float size = 64 - away * 12;
        draw_text(p.mid - draw_text_width(name, 64) * size / 128, p.base - away * 4, size, away < .5f ? DRAW_WHITE : DRAW_LIGHT, false, 1, "%s", name);
    }
    draw_commit(repaint, 0, DRAW_HEIGHT);
    return go;
}

static void erase(void) {
    if (text[0])
        text[strlen(text) - 1] = 0;
}

static void type(char c) {
    const int length = strlen(text);
    if (length >= keyboard.max || (c == ' ' && !length))
        return;
    text[length] = c;
    text[length + 1] = 0;
    if (length + 1 == keyboard.max)
        selected = DONE;
}

static void finish(void) {
    while (text[0] && text[strlen(text) - 1] == ' ')
        erase();
    strcpy(keyboard.text, text);
    keyboard.saved();
    menu_open_screen(NULL);
}

static void key(menu_key_t key) {
    static uint32_t last_turn;

    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV: {
        const int by = lv_tick_elaps(last_turn) < FAST_MS ? 2 : 1;
        last_turn = lv_tick_get();
        selected = (selected + (key == MENU_KEY_NEXT ? by : KEYS - by)) % KEYS;
        break;
    }
    case MENU_KEY_PRESS:
        if (selected == DONE)
            finish();
        else if (selected == DELETE)
            erase();
        else
            type(selected == SPACE ? ' ' : letters[selected]);
        break;
    case MENU_KEY_BACK:
    case MENU_KEY_HOLD:
        if (text[0])
            erase();
        else
            menu_open_screen(NULL); // keeps the old text
        break;
    }
}

void menu_type(const menu_keyboard_t *k) {
    static const menu_screen_t screen = {frame, key};
    keyboard = *k;
    keyboard.max = LV_MIN(k->max, (int)sizeof(text) - 1);
    snprintf(text, sizeof(text), "%.*s", keyboard.max, k->text);
    selected = 0;
    step(0);
    spring_snap(&s_x, s_x.target);
    spring_snap(&s_y, s_y.target);
    spring_snap(&s_w, s_w.target);
    spring_snap(&s_caret, s_caret.target);
    menu_open_screen(&screen);
}
