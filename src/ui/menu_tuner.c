#include "ui/menu_tuner.h"

#include "ui/menu_draw.h"
#include "ui/menu_hud.h"

#define LEFT   8
#define ROW_X  160 // middle of the first letter
#define CELL   38
#define BAND_Y 40
#define NUM_Y  92
#define SIZE   40
#define DIMMED 0xA0A0A0

static void draw_row(const char *letters, int selected, bool active, int base) {
    for (int i = 0; letters[i]; i++) {
        const char text[2] = {letters[i], 0};
        const float middle = ROW_X + i * CELL;
        draw_text(middle - draw_text_width(text, SIZE) / 2.f, base, SIZE, i == selected ? DRAW_WHITE : DIMMED, false, 1, "%s", text);
        if (i == selected && active)
            draw_box(middle - 12, base + 6, 24, 4, menu_hud_mark());
    }
}

void menu_tuner_draw(uint32_t *pixels, int channel, int freq, bool band_step) {
    static const char bands[] = "ABEFRL";
    const int band = (channel - 1) / 8, number = (channel - 1) % 8;

    draw_slot(0);
    draw_text(LEFT, BAND_Y, 52, DRAW_WHITE, false, 1, "%c%d", bands[band], number + 1);
    draw_text(LEFT, NUM_Y, SIZE, DRAW_WHITE, false, 1, "%d", freq);
    draw_row(bands, band, band_step, BAND_Y);
    draw_row("12345678", number, !band_step, NUM_Y);
    draw_to(pixels, 0, 0, MENU_TUNER_W, MENU_TUNER_H, 0);
    menu_hud_outline(pixels, MENU_TUNER_W, MENU_TUNER_H);
}
