#include "osd_digits.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "osd_digits_blur.h"
#include "osd_digits_font.h"

#define W            22
#define H            32
#define ROW          24 // W with zeros after it, so that the compiler can take 8 at once
#define PITCH        40.3f // from one character to the next
#define NEAR         1
#define DRIFT        3
#define MIN_MATCH    .7f
#define MIN_CLEAR    .3f
#define MIN_FIRST    .8f // digits that may be missing, the battery symbol is next to them
#define MAX_EMPTY    .5f
#define MIN_FOUND    .75f

// search in a picture of half the size
#define SW           (OSD_WIDTH / 2)
#define SH           (OSD_HEIGHT / 2)
#define TW           (W / 2)
#define TH           (H / 2)
#define TROW         16 // the same for TW
#define PROMISING    .25f // worse than the best digit
#define MIN_SYMBOL   .6f

// before that in one with a quarter of the size
#define QW           (OSD_WIDTH / 4)
#define QH           (OSD_HEIGHT / 4)
#define UW           5
#define UH           (H / 4)
#define UROW         8
#define MIN_ROUGH    .45f

#define MIN_CONTRAST 12
#define CANDIDATES   8 // for each font and symbol
#define SEARCH_PAUSE 3   // readings
#define SURE         40 // readings
#define DOUBT        12 // readings

enum { DOT = 10,
       VOLT,
       AMP };

typedef struct {
    int x, y; // middle of the symbol
} place_t;

#define SCALE 8192

static int16_t shapes[FONTS][GLYPHS][H * ROW];
static float alike[FONTS][10][10]; // digits with each other
static int16_t small[FONTS][2][TH * TROW], tiny[FONTS][2][UH * UROW];
static bool is_made[FONTS];
static float pitch;

static place_t places[2], seen[2]; // volts, amps
static int font, seen_font;
static bool found;
static int good, bad, pause;
static float last_amps;
static bool is_pal, is_narrow;
static volatile bool cancelled;

static void normalize(float *cell) {
    float mean = 0, sum = 0;
    for (int i = 0; i < W * H; i++)
        mean += cell[i];
    mean /= W * H;
    for (int i = 0; i < W * H; i++) {
        cell[i] -= mean;
        sum += cell[i] * cell[i];
    }
    sum = 1 / (sqrtf(sum) + 1e-3f);
    for (int i = 0; i < W * H; i++)
        cell[i] *= sum;
}

static int glyph_pixel(const uint32_t *glyph, int column, int row) {
    if (column < 0 || column >= 12 || row < 0 || row >= 18)
        return -1;
    const int v = glyph[row] >> (22 - 2 * column) & 3;
    return v == 2 ? 0 : v == 0 ? 1
                               : -1;
}

static void make_shape(const uint32_t *glyph, float *out) {
    const float wide = is_narrow ? .75f : 1, high = is_pal ? 480 / 576.f : 1;
    int columns[W][2 * REACH_X + 1];

    for (int x = 0; x < W; x++)
        for (int i = -REACH_X; i <= REACH_X; i++)
            columns[x][i + REACH_X] = floorf(((x - W / 2 + .5f) / wide + i) / GLYPH_SCALE_X + 6);
    memset(out, 0, W * H * sizeof(float));
    for (int y = 0; y < H; y++)
        for (int j = -REACH_Y; j <= REACH_Y; j++) {
            const int row = floorf(((y - H / 2 + .5f) / high + GLYPH_SHIFT_Y + j) / GLYPH_SCALE_Y + 9);
            int pixels[12];
            for (int i = 0; i < 12; i++)
                pixels[i] = glyph_pixel(glyph, i, row);
            for (int x = 0; x < W; x++)
                for (int i = 0; i <= 2 * REACH_X; i++) {
                    const int column = columns[x][i], v = column < 0 || column >= 12 ? -1 : pixels[column];
                    if (v >= 0)
                        out[y * W + x] += glyph_spread[v][j + REACH_Y][i];
                }
        }
    normalize(out);
}

// The shape in a smaller picture, without the columns that don't fill a whole pixel
static void make_smaller(const float *shape, int size, int w, int h, int row, int16_t *out) {
    float cell[TH * TW] = {0}, mean = 0, sum = 0;
    const int left = (W - w * size) / 2;
    for (int y = 0; y < h * size; y++)
        for (int x = 0; x < w * size; x++)
            cell[y / size * w + x / size] += shape[y * W + left + x];
    for (int i = 0; i < w * h; i++)
        mean += cell[i] / (w * h);
    for (int i = 0; i < w * h; i++)
        sum += (cell[i] - mean) * (cell[i] - mean);
    for (int i = 0; i < w * h; i++)
        out[i / w * row + i % w] = lroundf((cell[i] - mean) / sqrtf(sum) * SCALE);
}

static void make_font(int f) {
    float exact[GLYPHS][H * W];
    if (is_made[f])
        return;
    is_made[f] = true;
    for (int k = 0; k < GLYPHS; k++) {
        make_shape(font_glyphs[f][k], exact[k]);
        for (int i = 0; i < W * H; i++)
            shapes[f][k][i / W * ROW + i % W] = lroundf(exact[k][i] * SCALE);
    }
    for (int a = 0; a < 10; a++)
        for (int b = 0; b < 10; b++) {
            float sum = 0;
            for (int i = 0; i < W * H; i++)
                sum += exact[a][i] * exact[b][i];
            alike[f][a][b] = sum;
        }
    for (int k = 0; k < 2; k++) {
        make_smaller(exact[VOLT + k], 2, TW, TH, TROW, small[f][k]);
        make_smaller(exact[VOLT + k], 4, UW, UH, UROW, tiny[f][k]);
    }
}

void osd_digits_start(bool pal, bool narrow, const osd_place_t *known) {
    found = known && known->pal == pal && known->narrow == narrow && known->font >= 0 && known->font < FONTS;
    if (found) {
        places[0] = (place_t){known->volts_x, known->volts_y};
        places[1] = (place_t){known->amps_x, known->amps_y};
        font = known->font;
    }
    if (pal != is_pal || narrow != is_narrow)
        memset(is_made, 0, sizeof(is_made));
    is_pal = pal, is_narrow = narrow;
    good = bad = pause = 0;
    last_amps = -1;
    seen_font = -1;
    pitch = narrow ? PITCH * .75f : PITCH;
    cancelled = false;
}

void osd_digits_cancel(void) {
    cancelled = true;
}

bool osd_digits_place(osd_place_t *place) {
    if (!found || good < SURE)
        return false;
    *place = (osd_place_t){is_pal, is_narrow, font, places[0].x, places[0].y, places[1].x, places[1].y};
    return true;
}

// Once it is sure, they stay there: the page after landing has such numbers too
static bool is_searching(void) {
    return !found || (good < SURE && bad >= DOUBT && bad > good);
}

bool osd_digits_needs(int row) {
    const int reach = H / 2 + 2 * DRIFT + NEAR;
    return (is_searching() && pause <= 0) || (found && (abs(row - places[0].y) <= reach || abs(row - places[1].y) <= reach));
}

// Sum of the products with a shape, it does not matter how bright the picture is there
static int32_t multiply(const uint8_t *cell, const int16_t *shape) {
    int32_t sum = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < ROW; x++)
            sum += cell[y * OSD_WIDTH + x] * shape[y * ROW + x];
    return sum;
}

static const uint8_t *get_cell(const uint8_t *picture, int cx, int cy, float *scale) {
    if (cx < W / 2 || cy < H / 2 || cx - W / 2 + ROW > OSD_WIDTH || cy + H / 2 > OSD_HEIGHT)
        return NULL;
    const uint8_t *cell = &picture[(cy - H / 2) * OSD_WIDTH + cx - W / 2];
    uint32_t sum = 0, squares = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const uint16_t v = cell[y * OSD_WIDTH + x];
            sum += v, squares += (uint16_t)(v * v);
        }
    *scale = 1 / (SCALE * (sqrtf(squares - (float)sum * sum / (W * H)) + 1e-3f));
    return cell;
}

typedef struct {
    float match;
    int glyph, x, y;
} match_t;

// First every second place, then the ones around the best with the digits that are still possible
static match_t best_match(const uint8_t *picture, int f, int from, int to, float x, int y, int reach) {
    match_t best = {.match = -1, .glyph = -1};
    float most[GLYPHS], scale;
    const int cx = lroundf(x), wide = reach & ~1;

    for (int k = from; k <= to; k++)
        most[k] = -1;
    for (int dy = -wide; dy <= wide; dy += 2)
        for (int dx = -wide; dx <= wide; dx += 2) {
            const uint8_t *cell = get_cell(picture, cx + dx, y + dy, &scale);
            for (int k = from; cell && k <= to; k++) {
                const float match = multiply(cell, shapes[f][k]) * scale;
                most[k] = fmaxf(most[k], match);
                if (match > best.match)
                    best = (match_t){match, k, cx + dx, y + dy};
            }
        }
    const match_t first = best;
    if (first.glyph < 0)
        return best;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            const uint8_t *cell = dx || dy ? get_cell(picture, first.x + dx, first.y + dy, &scale) : NULL;
            for (int k = from; cell && k <= to; k++) {
                if (most[k] < first.match - PROMISING)
                    continue;
                const float match = multiply(cell, shapes[f][k]) * scale;
                if (match > best.match)
                    best = (match_t){match, k, first.x + dx, first.y + dy};
            }
        }
    return best;
}

// Compares only where two digits differ: 1 = clearly this one, -1 = clearly the other
static bool is_clear(const uint8_t *picture, const match_t *m, int f) {
    float scale;
    if (m->match < MIN_MATCH || m->glyph > 9)
        return false;
    const uint8_t *cell = get_cell(picture, m->x, m->y, &scale);
    for (int k = 0; k < 10; k++)
        if (k != m->glyph && 1 - multiply(cell, shapes[f][k]) * scale / m->match < MIN_CLEAR * (1 - alike[f][m->glyph][k]))
            return false;
    return true;
}

// The number to the left of the symbol: 3.92 or 16.8
static float read_number(const uint8_t *picture, int f, place_t p, int reach, float *match, place_t *exact) {
    match_t m = best_match(picture, f, 0, 9, p.x - pitch, p.y, reach);
    float value, unit = 1, sum = m.match;
    int count = 1, at = 3; // the digit before the dot

    if (!is_clear(picture, &m, f))
        return -1;
    const float x = m.x + pitch;
    const int y = m.y;
    value = m.glyph;

    m = best_match(picture, f, 0, DOT, x - 2 * pitch, y, NEAR);
    if (m.glyph != DOT) {
        if (!is_clear(picture, &m, f))
            return -1;
        value += 10 * m.glyph, unit = 10, at = 4;
        sum += m.match, count++;
        m = best_match(picture, f, DOT, DOT, x - 3 * pitch, y, NEAR);
    }
    if (match && m.match < MIN_SYMBOL)
        return -1;
    unit *= 10;
    const float parts = unit;
    m = best_match(picture, f, 0, 9, x - at * pitch, y, NEAR);
    if (!is_clear(picture, &m, f))
        return -1;
    value += unit * m.glyph;
    sum += m.match, count++;
    for (int i = 0; i < 2; i++) {
        unit *= 10;
        m = best_match(picture, f, 0, 9, x - ++at * pitch, y, NEAR);
        if (m.match < MAX_EMPTY)
            break;
        if (m.match < MIN_FIRST || !is_clear(picture, &m, f))
            return -1;
        value += unit * m.glyph;
    }
    if (match)
        *match = sum / count;
    if (exact)
        *exact = (place_t){lroundf(x), y};
    return value / parts;
}

typedef struct {
    float match;
    int x, y; // in the small picture
} candidate_t;

typedef struct {
    candidate_t c[CANDIDATES];
    int count;
} candidates_t;

static void add_candidate(candidates_t *list, candidate_t new) {
    int worst = 0;
    for (int i = 0; i < list->count; i++) {
        candidate_t *c = &list->c[i];
        if (abs(c->x - new.x) < TW && abs(c->y - new.y) < TH) {
            if (new.match > c->match)
                *c = new;
            return;
        }
        if (c->match < list->c[worst].match)
            worst = i;
    }
    if (list->count < CANDIDATES)
        list->c[list->count++] = new;
    else if (new.match > list->c[worst].match)
        list->c[worst] = new;
}

static float match_small(const uint8_t *cell, const int16_t *shape) {
    int32_t product = 0, sum = 0, squares = 0;
    for (int y = 0; y < TH; y++)
        for (int x = 0; x < TROW; x++)
            product += cell[y * (SW + TROW) + x] * shape[y * TROW + x];
    for (int y = 0; y < TH; y++)
        for (int x = 0; x < TW; x++) {
            const int v = cell[y * (SW + TROW) + x];
            sum += v, squares += v * v;
        }
    return product / (SCALE * (sqrtf(squares - (float)sum * sum / (TH * TW)) + 1e-3f));
}

static void find_symbols(const uint8_t *picture, candidates_t list[FONTS][2]) {
    static uint8_t half[SH][SW + TROW], quarter[QH][QW + UROW];

    for (int y = 0; y < SH; y++) {
        const uint8_t *p = &picture[2 * y * OSD_WIDTH];
        for (int x = 0; x < SW; x++)
            half[y][x] = (p[2 * x] + p[2 * x + 1] + p[2 * x + OSD_WIDTH] + p[2 * x + OSD_WIDTH + 1] + 2) >> 2;
    }
    for (int y = 0; y < QH; y++)
        for (int x = 0; x < QW; x++)
            quarter[y][x] = (half[2 * y][2 * x] + half[2 * y][2 * x + 1] + half[2 * y + 1][2 * x] + half[2 * y + 1][2 * x + 1] + 2) >> 2;

    for (int y = 1; y + UH < QH && !cancelled; y++)
        for (int x = lroundf(pitch / 2); x + UW < QW; x++) {
            int16_t cell[UH * UROW];
            int32_t sum = 0, squares = 0;
            for (int j = 0; j < UH; j++)
                for (int i = 0; i < UROW; i++)
                    cell[j * UROW + i] = quarter[y + j][x + i];
            for (int j = 0; j < UH; j++)
                for (int i = 0; i < UW; i++) {
                    const int v = cell[j * UROW + i];
                    sum += v, squares += v * v;
                }
            const float spread = squares - (float)sum * sum / (UH * UW);
            if (spread < MIN_CONTRAST * MIN_CONTRAST * UH * UW)
                continue;
            const int32_t least = MIN_ROUGH * SCALE * sqrtf(spread);
            for (int n = 0; n < 2 * FONTS; n++) {
                const int f = n / 2, k = n % 2;
                int32_t match = 0;
                for (int i = 0; i < UH * UROW; i++)
                    match += cell[i] * tiny[f][k][i];
                if (match < least)
                    continue;
                // this pixel is in the middle of 2 x 2, and half a column was left out
                for (int i = 0; i < 9; i++) {
                    const int cx = 2 * x - i % 3 + 1, cy = 2 * y + i / 3 - 1;
                    const float better = match_small(&half[cy][cx], small[f][k]);
                    if (better > MIN_SYMBOL)
                        add_candidate(&list[f][k], (candidate_t){better, cx + TW / 2, cy + TH / 2});
                }
            }
        }
}

// Both numbers in the same font, twice in the same place
static void search(const uint8_t *picture) {
    candidates_t list[FONTS][2] = {0};
    float best = 0;
    int best_font = -1;
    place_t best_places[2] = {{0}};

    for (int f = 0; f < FONTS; f++)
        make_font(f);
    find_symbols(picture, list);
    for (int f = 0; f < FONTS && !cancelled; f++) {
        float matches[2] = {0}, volts = 0;
        place_t p[2] = {{0}};
        for (int i = 0; i < 2 * CANDIDATES; i++) {
            const int k = i / CANDIDATES;
            const candidate_t *c = &list[f][k].c[i % CANDIDATES];
            if (i % CANDIDATES >= list[f][k].count)
                continue;
            const match_t m = best_match(picture, f, VOLT, AMP, 2 * c->x, 2 * c->y, DRIFT);
            if (m.match < MIN_MATCH || m.glyph != VOLT + k)
                continue;
            float match;
            const place_t place = {m.x, m.y};
            const float value = read_number(picture, f, place, NEAR, &match, NULL);
            if (value < 0 || match < MIN_FOUND)
                continue;
            // the voltage of the whole battery instead of one cell, if there are both
            if (k == 0 ? value > volts + .02f : match > matches[1])
                matches[k] = match, p[k] = place, volts = k ? volts : value;
        }
        if (matches[0] > 0 && matches[1] > 0 && matches[0] + matches[1] > best) {
            best = matches[0] + matches[1], best_font = f;
            memcpy(best_places, p, sizeof(p));
        }
    }
    if (best_font < 0 || cancelled)
        return;
    bool again = best_font == seen_font;
    for (int k = 0; k < 2; k++)
        again &= abs(seen[k].x - best_places[k].x) <= DRIFT && abs(seen[k].y - best_places[k].y) <= DRIFT;
    memcpy(seen, best_places, sizeof(seen));
    seen_font = best_font;
    if (!again)
        return;
    memcpy(places, best_places, sizeof(places));
    font = best_font;
    found = true;
    good = bad = 0;
}

static float read_place(const uint8_t *picture, place_t *p, int reach) {
    place_t exact;
    const float value = read_number(picture, font, *p, reach, NULL, &exact);
    if (value >= 0) { // follows slowly, a single picture can be shifted
        p->x += (exact.x > p->x) - (exact.x < p->x);
        p->y += (exact.y > p->y) - (exact.y < p->y);
    }
    return value;
}

osd_numbers_t osd_digits_read(const uint8_t *picture) {
    if (is_searching() && pause-- <= 0) {
        search(picture);
        pause = SEARCH_PAUSE;
    }
    if (!found)
        return (osd_numbers_t){-1, -1};
    make_font(font);
    // the picture can be some pixels further than in the last recording
    const int reach = good < SURE ? 2 * DRIFT : DRIFT;
    const osd_numbers_t n = {read_place(picture, &places[0], reach), read_place(picture, &places[1], reach)};
    // numbers that stay the same can be from the page after landing
    if (n.volts < 0 || n.amps < 0)
        bad++;
    else if (n.amps != last_amps)
        good++, last_amps = n.amps;
    return n;
}
