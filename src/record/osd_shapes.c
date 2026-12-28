#include "osd_shapes.h"

#include <math.h>
#include <string.h>

#include "osd_digits_blur.h"
#include "osd_digits_font.h"

_Static_assert(FONTS == OSD_FONTS && GLYPHS == SHAPES, "osd_digits_font.h has other fonts or glyphs");

static void normalize(float *cell) {
    float mean = 0, sum = 0;
    for (int i = 0; i < CELL_W * CELL_H; i++)
        mean += cell[i];
    mean /= CELL_W * CELL_H;
    for (int i = 0; i < CELL_W * CELL_H; i++) {
        cell[i] -= mean;
        sum += cell[i] * cell[i];
    }
    sum = 1 / (sqrtf(sum) + 1e-3f);
    for (int i = 0; i < CELL_W * CELL_H; i++)
        cell[i] *= sum;
}

static int glyph_pixel(const uint32_t *glyph, int column, int row) {
    if (column < 0 || column >= 12 || row < 0 || row >= 18)
        return -1;
    const int v = glyph[row] >> (22 - 2 * column) & 3;
    return v == 2 ? 0 : v == 0 ? 1
                               : -1;
}

static void make_shape(const uint32_t *glyph, float wide, float high, float *out) {
    int columns[CELL_W][2 * REACH_X + 1];

    for (int x = 0; x < CELL_W; x++)
        for (int i = -REACH_X; i <= REACH_X; i++)
            columns[x][i + REACH_X] = floorf(((x - CELL_W / 2 + .5f) / wide + i) / GLYPH_SCALE_X + 6);
    memset(out, 0, CELL_W * CELL_H * sizeof(float));
    for (int y = 0; y < CELL_H; y++)
        for (int j = -REACH_Y; j <= REACH_Y; j++) {
            const int row = floorf(((y - CELL_H / 2 + .5f) / high + GLYPH_SHIFT_Y + j) / GLYPH_SCALE_Y + 9);
            int pixels[12];
            for (int i = 0; i < 12; i++)
                pixels[i] = glyph_pixel(glyph, i, row);
            for (int x = 0; x < CELL_W; x++)
                for (int i = 0; i <= 2 * REACH_X; i++) {
                    const int column = columns[x][i], v = column < 0 || column >= 12 ? -1 : pixels[column];
                    if (v >= 0)
                        out[y * CELL_W + x] += glyph_spread[v][j + REACH_Y][i];
                }
        }
    normalize(out);
}

// The shape in a smaller picture, without the columns that don't fill a whole pixel
static void make_smaller(const float *shape, int size, int w, int h, int row, int16_t *out) {
    float cell[HALF_H * HALF_W] = {0}, mean = 0, sum = 0;
    const int left = (CELL_W - w * size) / 2;
    for (int y = 0; y < h * size; y++)
        for (int x = 0; x < w * size; x++)
            cell[y / size * w + x / size] += shape[y * CELL_W + left + x];
    for (int i = 0; i < w * h; i++)
        mean += cell[i] / (w * h);
    for (int i = 0; i < w * h; i++)
        sum += (cell[i] - mean) * (cell[i] - mean);
    for (int i = 0; i < w * h; i++)
        out[i / w * row + i % w] = lroundf((cell[i] - mean) / sqrtf(sum) * SHAPE_SCALE);
}

static void make_font(int f, bool pal, bool narrow, osd_shapes_t *s) {
    const float wide = narrow ? .75f : 1, high = pal ? 480 / 576.f : 1;
    float exact[SHAPES][CELL_H * CELL_W];

    for (int k = 0; k < SHAPES; k++) {
        make_shape(font_glyphs[f][k], wide, high, exact[k]);
        for (int i = 0; i < CELL_W * CELL_H; i++)
            s->full[k][i / CELL_W * CELL_ROW + i % CELL_W] = lroundf(exact[k][i] * SHAPE_SCALE);
    }
    for (int a = 0; a < 10; a++)
        for (int b = 0; b < 10; b++) {
            float sum = 0;
            for (int i = 0; i < CELL_W * CELL_H; i++)
                sum += exact[a][i] * exact[b][i];
            s->alike[a][b] = sum;
        }
    for (int k = 0; k < 2; k++) {
        make_smaller(exact[VOLT + k], 2, HALF_W, HALF_H, HALF_ROW, s->half[k]);
        make_smaller(exact[VOLT + k], 4, QUARTER_W, QUARTER_H, QUARTER_ROW, s->quarter[k]);
    }
}

const osd_shapes_t *osd_shapes(int font, bool pal, bool narrow) {
    static osd_shapes_t shapes[FONTS];
    static int made_for[FONTS]; // 0 = not made
    const int kind = 1 + pal + 2 * narrow;

    if (made_for[font] != kind) {
        make_font(font, pal, narrow, &shapes[font]);
        made_for[font] = kind;
    }
    return &shapes[font];
}
