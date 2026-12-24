#include "ui/menu_screen.h"

#ifdef HDZBOXPRO

#include <math.h>
#include <stdint.h>

#include "ui/ui_porting.h"

#define WIDTH  1280
#define HEIGHT 720
#define SPOKES 36

static float wheel(float x, float y, float radius) {
    const float r = sqrtf(x * x + y * y);
    if (r >= radius)
        return 0;
    const float edge = sinf(atan2f(y, x) * SPOKES) * r / SPOKES;
    return fminf(1, fmaxf(0, .5f + edge)) * fminf(1, radius - r);
}

static bool frame(float dt, bool repaint) {
    static uint32_t row[WIDTH];
    if (!repaint)
        return false;
    for (int y = 0; y < HEIGHT; y++) {
        const float cy = y - HEIGHT / 2 + .5f, small_y = fabsf(cy) - 208;
        for (int x = 0; x < WIDTH; x++) {
            const float cx = x - WIDTH / 2 + .5f;
            const float v = fmaxf(wheel(cx, cy, 346), wheel(fabsf(cx) - 488, small_y, 151));
            row[x] = 0xFF000000 | (int)(v * 255) * 0x010101;
        }
        ui_flush_row(row, y);
    }
    ui_flush_end(0, HEIGHT);
    return false;
}

static void key(menu_key_t key) {
    menu_open_screen(NULL);
}

void menu_open_focus(void) {
    static const menu_screen_t screen = {frame, key};
    menu_open_screen(&screen);
}

#endif
