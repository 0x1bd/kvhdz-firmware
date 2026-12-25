#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define MENU_HUD_W 1280
#define MENU_HUD_H 54
#define HUD_ITEMS  14

typedef struct {
    char text[28];
    uint32_t color;
    bool changing; // keeps room for the widest digits, so that the rest stays in place
    int bars, level[4]; // 0 to 5, drawn after the text
} hud_item_t;

typedef struct {
    int x;          // where the text starts
    float scale;    // 1 = full height, gets smaller if there is too much to show
    char front[12]; // empty = none
    hud_item_t items[HUD_ITEMS];
    int count;
    char warnings[3][28];
    int warning_count;
} hud_t;

hud_item_t *menu_hud_item(hud_t *hud, uint32_t color, const char *fmt, ...);
void menu_hud_warning(hud_t *hud, const char *fmt, ...);

typedef struct {
    int x, w, h; // w 0 = nothing to show
} hud_area_t;

// pixels has room for MENU_HUD_W * MENU_HUD_H, the rows are area.w wide
hud_area_t menu_hud_draw(uint32_t *pixels, const hud_t *hud);

#ifdef __cplusplus
}
#endif
