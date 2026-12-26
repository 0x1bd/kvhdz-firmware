#include "ui/menu_lv_font.h"

#include "ui/menu_font.h"

static const menu_glyph_t *glyph(const lv_font_t *font, uint32_t letter) {
    return &menu_glyphs[((const menu_font_t *)font->dsc)->first + (letter >= 32 && letter < 127 ? letter - 32 : 0)];
}

static bool get_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *out, uint32_t letter, uint32_t next) {
    if (letter < 32 || letter > 126)
        return false;
    const menu_glyph_t *g = glyph(font, letter);
    out->adv_w = (g->advance + 8) / 16;
    out->box_w = g->w, out->box_h = g->h;
    out->ofs_x = g->x, out->ofs_y = -g->y - g->h;
    out->bpp = 4;
    out->is_placeholder = false;
    return true;
}

static const uint8_t *get_bitmap(const lv_font_t *font, uint32_t letter) {
    static uint8_t packed[60 * 90 / 2]; // LVGL wants rows without padding
    const menu_glyph_t *g = glyph(font, letter);
    const uint8_t *src = &menu_font_data[g->offset];
    const int stride = (g->w + 1) / 2;
    int out = 0;

    if (g->w * g->h > (int)sizeof(packed) * 2)
        return NULL;
    for (int y = 0; y < g->h; y++)
        for (int x = 0; x < g->w; x++, out++) {
            const uint8_t two = src[y * stride + x / 2], v = x & 1 ? two & 15 : two >> 4;
            if (out & 1)
                packed[out / 2] |= v;
            else
                packed[out / 2] = v << 4;
        }
    return packed;
}

const lv_font_t menu_lv_font = {
    .get_glyph_dsc = get_glyph,
    .get_glyph_bitmap = get_bitmap,
    .line_height = 46,
    .base_line = 12, // room below the letters
    .dsc = &menu_font_sizes[0],
};

const lv_font_t menu_lv_font_large = {
    .get_glyph_dsc = get_glyph,
    .get_glyph_bitmap = get_bitmap,
    .line_height = 69,
    .base_line = 18,
    .dsc = &menu_font_sizes[3],
};
