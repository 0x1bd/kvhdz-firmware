#include "ui/menu_tuner.h"

#ifdef HDZBOXPRO

#include "ui/menu_draw.h"

#define LEFT   (1280 - MENU_TUNER_W) // the slab always reaches the right edge
#define SLAB_X (LEFT + 196)
#define CELL   50

static void draw_row(const char *letters, int selected, bool active, int base) {
    for (int i = 0; letters[i]; i++) {
        const char text[2] = {letters[i], 0};
        const bool on = i == selected;
        const int size = on && active ? 92 : 52;
        const uint32_t color = on ? DRAW_WHITE : active ? draw_mix(DRAW_RED, DRAW_WHITE, .6f)
                                                        : DRAW_GRAY;
        const float middle = SLAB_X + 76 + i * CELL;
        draw_text(middle - draw_text_width(text, size) / 2.f, base, size, color, false, 1, "%s", text);
    }
}

void menu_tuner_draw(uint32_t *pixels, int channel, int freq, bool band_step) {
    static const char bands[] = "ABEFRL";
    const int band = (channel - 1) / 8, number = (channel - 1) % 8;
    const int slab_y = band_step ? 8 : MENU_TUNER_H - DRAW_SLAB_H - 8;

    draw_slot(0);
    draw_slab(SLAB_X, slab_y);
    draw_text(LEFT + 28, 122, 130, DRAW_WHITE, false, 1, "%c%d", bands[band], number + 1);
    draw_text(LEFT + 30, 168, 40, DRAW_LIGHT, false, 1, "%d", freq);
    draw_row(bands, band, band_step, band_step ? slab_y + 78 : 52);
    draw_row("12345678", number, !band_step, band_step ? 172 : slab_y + 78);
    draw_to(pixels, LEFT, 0, MENU_TUNER_W, MENU_TUNER_H, 0x010101);
}

#endif
