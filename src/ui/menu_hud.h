#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define MENU_HUD_W 1280
#define MENU_HUD_H 50
#define HUD_ITEMS  18

typedef enum {
    HUD_TEXT,
    HUD_RECORDING, // a red dot before the text
    HUD_SIGNAL,    // level[0] is 0 to 5
    HUD_ANTENNAS,  // bars levels, 0 to 5
    HUD_METER,     // level[0] is 0 to 100
} hud_kind_t;

typedef struct {
    hud_kind_t kind;
    char text[28];
    uint32_t color;
    bool changing; // keeps room for the widest digits, so that the rest stays in place
    int bars, level[4];
    bool marked; // gets a line below it
} hud_item_t;

typedef struct {
    int x;       // where the first item starts
    float scale; // 1 = full height, gets smaller if there is too much to show
    hud_item_t items[HUD_ITEMS];
    int count;
} hud_t;

uint32_t menu_hud_mark(void); // color of the line under the selected part
hud_item_t *menu_hud_item(hud_t *hud, hud_kind_t kind, uint32_t color, const char *fmt, ...);

typedef struct {
    int x, w, h; // w 0 = nothing to show
} hud_area_t;

// pixels has room for MENU_HUD_W * MENU_HUD_H, the rows are area.w wide
hud_area_t menu_hud_draw(uint32_t *pixels, const hud_t *hud);

// Shows the video instead of black. It can't be mixed with other colors, so soft edges get a dark outline.
// Up to MENU_HUD_W * MENU_HUD_H pixels.
void menu_hud_outline(uint32_t *pixels, int w, int h);

#ifdef __cplusplus
}
#endif
