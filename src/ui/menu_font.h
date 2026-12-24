#pragma once

#include <stdint.h>

typedef struct {
    uint32_t offset;
    uint8_t w, h;
    int16_t x, y;
    uint16_t advance; // 1/16 px
    uint8_t ch;
} menu_glyph_t;

typedef struct {
    uint16_t size, first, num;
} menu_font_t;

extern const uint8_t menu_font_data[]; // 4 bit per pixel
extern const menu_glyph_t menu_glyphs[];
extern const menu_font_t menu_font_sizes[];
extern const int menu_font_size_num;
