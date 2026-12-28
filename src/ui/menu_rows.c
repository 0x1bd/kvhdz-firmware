#include "ui/menu_rows.h"

#include <lvgl/lvgl.h>

#include "ui/menu_draw.h"

#define ROW_H 74

void menu_rows_draw(const spring_t *position, int count, float alpha, void (*name)(int i, char *buf, int len)) {
    char text[64];
    const int first = (int)position->p - 4;
    for (int i = first; i < first + 10; i++) {
        const float d = i - position->p, away = fminf(1, fabsf(d));
        const float y = ROWS_BASE_Y + d * ROW_H + (d > 0 ? away * 24 : -away * 22);
        if (i < 0 || i >= count || d <= -4 || d >= 4) {
            draw_text(0, 0, 40, 0, false, 0, "");
            continue;
        }
        name(i, text, sizeof(text));
        draw_text(80, y, draw_text_fit(text, 92 - away * 40, 490), away < .5f ? DRAW_WHITE : DRAW_LIGHT, false, alpha * LV_CLAMP(0, 2 * (4 - fabsf(d)), 1), "%s", text);
    }
}
