#include "osd_digits.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "osd_shapes.h"

#define PITCH 40.3f // from one character to the next
#define NEAR  1     // pixels that a character can be off
#define DRIFT 3     // the same for a whole number

// How well a character has to match, 1 = perfect
#define MIN_ROUGH  .45f // for symbols in the smallest picture
#define MIN_HALF   .5f // in the picture of half the size
#define MIN_SYMBOL .6f
#define MIN_MATCH  .7f
#define MIN_ANY    .62f // the same on any background
#define MIN_FOUND  .75f // average of a number in a new place
#define MIN_FIRST  .8f  // digits that may be missing, the battery symbol is next to them
#define MAX_EMPTY  .5f
#define MIN_CLEAR  .3f  // than any other digit, see is_clear()
#define PROMISING  .25f // so much worse than the best is still worth a closer look

#define MIN_CONTRAST 12
#define CANDIDATES   8 // for each font and symbol

// readings
#define SEARCH_PAUSE 3
#define MORE_PAUSE   20 // when only one of the numbers is missing
#define SURE         40
#define DOUBT        12
#define MAH_GOOD     4  // they change less often than amps
#define MAH_STEP     20
#define LEAST_MAH    10 // to find them, a single digit could be anything

#define HALF_WIDTH     (OSD_WIDTH / 2)
#define HALF_HEIGHT    (OSD_HEIGHT / 2)
#define QUARTER_WIDTH  (OSD_WIDTH / 4)
#define QUARTER_HEIGHT (OSD_HEIGHT / 4)

typedef struct {
    int x, y; // middle of the symbol, x = 0: not there
} place_t;

typedef struct {
    int font;
    place_t at[SYMBOLS]; // volts, amps, mah
} layout_t;

typedef struct {
    float match;
    int glyph, x, y;
} match_t;

typedef struct {
    float match;
    int x, y; // in the picture of half the size
} candidate_t;

typedef struct {
    candidate_t c[CANDIDATES];
    int count;
} candidates_t;

static bool is_pal, is_narrow;
static float pitch;

static layout_t layout, last_found; // last_found.font is -1 without one
static bool has_layout;
static int good, bad, pause; // readings in this place, readings until the next search
static float last_amps, last_mah;
static volatile bool cancelled;

void osd_digits_start(bool pal, bool narrow, const osd_place_t *known) {
    has_layout = known && known->pal == pal && known->narrow == narrow && known->font >= 0 && known->font < OSD_FONTS;
    if (has_layout)
        layout = (layout_t){known->font, {{known->volts_x, known->volts_y}, {known->amps_x, known->amps_y}, {known->mah_x, known->mah_y}}};
    is_pal = pal, is_narrow = narrow;
    pitch = narrow ? PITCH * .75f : PITCH;
    good = bad = pause = 0;
    last_amps = last_mah = -1;
    last_found.font = -1;
    cancelled = false;
}

void osd_digits_cancel(void) {
    cancelled = true;
}

bool osd_digits_place(osd_place_t *place) {
    if (!has_layout || good < SURE)
        return false;
    const place_t *at = layout.at;
    *place = (osd_place_t){is_pal, is_narrow, layout.font, at[0].x, at[0].y, at[1].x, at[1].y, at[2].x, at[2].y};
    return true;
}

static bool is_doubtful(void) {
    return bad >= DOUBT && bad > good;
}

// Once it is sure, they stay there: the page after landing has such numbers too
static bool is_searching(void) {
    return !has_layout || (good < SURE && (!layout.at[1].x || !layout.at[2].x || is_doubtful()));
}

bool osd_digits_needs(int row) {
    const int reach = CELL_H / 2 + 2 * DRIFT + NEAR;
    if (is_searching() && pause <= 0)
        return true;
    for (int i = 0; has_layout && i < SYMBOLS; i++)
        if (layout.at[i].x && abs(row - layout.at[i].y) <= reach)
            return true;
    return false;
}

// ---------------------------------------------------------------- one character

// Sum of the products with a shape, it does not matter how bright the picture is there
static int32_t multiply(const uint8_t *cell, const int16_t *shape) {
    int32_t sum = 0;
    for (int y = 0; y < CELL_H; y++)
        for (int x = 0; x < CELL_ROW; x++)
            sum += cell[y * OSD_WIDTH + x] * shape[y * CELL_ROW + x];
    return sum;
}

// How well the cell fits, any = on any background
static float match_shape(const uint8_t *cell, const osd_shapes_t *s, int k, float scale, bool any) {
    const float full = multiply(cell, s->full[k]) * scale;
    if (!any)
        return full;
    const float other = multiply(cell, s->other[k]) * scale, angle = atan2f(other, full);
    const float nearest = fminf(fmaxf(angle, s->black[k]), s->white[k]);
    return sqrtf(full * full + other * other) * cosf(angle - nearest);
}

static float scale_of(uint32_t sum, uint32_t squares, int pixels) {
    return 1 / (SHAPE_SCALE * (sqrtf(squares - (float)sum * sum / pixels) + 1e-3f));
}

// scale turns the result of multiply() into a match, 1 = perfect
static const uint8_t *get_cell(const uint8_t *picture, int cx, int cy, float *scale) {
    if (cx < CELL_W / 2 || cy < CELL_H / 2 || cx - CELL_W / 2 + CELL_ROW > OSD_WIDTH || cy + CELL_H / 2 > OSD_HEIGHT)
        return NULL;
    const uint8_t *cell = &picture[(cy - CELL_H / 2) * OSD_WIDTH + cx - CELL_W / 2];
    uint32_t sum = 0, squares = 0;
    for (int y = 0; y < CELL_H; y++)
        for (int x = 0; x < CELL_W; x++) {
            const uint16_t v = cell[y * OSD_WIDTH + x];
            sum += v, squares += (uint16_t)(v * v);
        }
    *scale = scale_of(sum, squares, CELL_W * CELL_H);
    return cell;
}

// First every second place, then the ones around the best with the characters that are still possible
static match_t best_match(const uint8_t *picture, const osd_shapes_t *s, int from, int to, float x, int y, int reach, bool any) {
    match_t best = {.match = -1, .glyph = -1};
    float most[SHAPES], scale;
    const int cx = lroundf(x), wide = reach & ~1;

    for (int k = from; k <= to; k++)
        most[k] = -1;
    for (int dy = -wide; dy <= wide; dy += 2)
        for (int dx = -wide; dx <= wide; dx += 2) {
            const uint8_t *cell = get_cell(picture, cx + dx, y + dy, &scale);
            for (int k = from; cell && k <= to; k++) {
                const float match = match_shape(cell, s, k, scale, any);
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
                const float match = match_shape(cell, s, k, scale, any);
                if (match > best.match)
                    best = (match_t){match, k, first.x + dx, first.y + dy};
            }
        }
    return best;
}

// Compares only where two digits differ
static bool is_clear(const uint8_t *picture, const osd_shapes_t *s, const match_t *m, int from, int to, bool any) {
    float scale;
    if (m->match < (any ? MIN_ANY : MIN_MATCH) || m->glyph > 9)
        return false;
    const uint8_t *cell = get_cell(picture, m->x, m->y, &scale);
    for (int k = from; k <= to; k++)
        if (k != m->glyph && 1 - match_shape(cell, s, k, scale, any) / m->match < MIN_CLEAR * (1 - s->alike[m->glyph][k]))
            return false;
    return true;
}

// ---------------------------------------------------------------- one number

typedef struct {
    float value; // -1 = not sure
    float match; // average
    bool has_dot;
    place_t exact;
} number_t;

// The number to the left of the symbol, 3.92 or 16.8, from right to left. mAh have no dot
static number_t read_on(const uint8_t *picture, const osd_shapes_t *s, int symbol, place_t p, int reach, bool any) {
    number_t n = {.value = -1};

    match_t m = best_match(picture, s, 0, 9, p.x - pitch, p.y, reach, any);
    if (!is_clear(picture, s, &m, 0, 9, any))
        return n;
    const float x = m.x + pitch;
    const int y = m.y;
    float value = m.glyph, unit = 10, sum = m.match;
    int count = 1, at = 1; // characters from the symbol
    float parts = 1;

    // one or two digits after the dot
    if (symbol != MAH) {
        m = best_match(picture, s, 0, DOT, x - ++at * pitch, y, NEAR, any);
        if (m.glyph != DOT) {
            if (!is_clear(picture, s, &m, 0, 9, any))
                return n;
            value += unit * m.glyph, unit *= 10;
            sum += m.match, count++;
            m = best_match(picture, s, DOT, DOT, x - ++at * pitch, y, NEAR, any);
        }
        n.has_dot = m.match >= MIN_SYMBOL;
        parts = unit;
    }

    // the ones before it
    const int most = symbol == VOLT ? 2 : symbol == AMP ? 3 : 4;
    for (int i = symbol == MAH; i < most; i++) {
        // no battery has 70 volts, but 1 and 7 can look the same
        const int from = symbol == VOLT && i ? 1 : 0, to = symbol == VOLT && i ? 5 : 9;
        const float cx = x - ++at * pitch;
        m = best_match(picture, s, from, to, cx, y, NEAR, any);
        if (i && m.match < MAX_EMPTY && (any || best_match(picture, s, from, to, cx, y, NEAR, true).match < MAX_EMPTY))
            break;
        if ((i && symbol != MAH && m.match < MIN_FIRST) || !is_clear(picture, s, &m, from, to, any))
            return n;
        value += unit * m.glyph, unit *= 10;
        if (!i)
            sum += m.match, count++;
    }
    n.value = value / parts;
    n.match = sum / count;
    n.exact = (place_t){lroundf(x), y};
    return n;
}

// Most backgrounds are neither very bright nor very dark, then the usual shape is the surest
static number_t read_number(const uint8_t *picture, const osd_shapes_t *s, int symbol, place_t p, int reach) {
    const number_t n = read_on(picture, s, symbol, p, reach, false);
    return n.value >= 0 ? n : read_on(picture, s, symbol, p, reach, true);
}

// ---------------------------------------------------------------- the search

static void add_candidate(candidates_t *list, candidate_t new) {
    int worst = 0;
    for (int i = 0; i < list->count; i++) {
        candidate_t *c = &list->c[i];
        if (abs(c->x - new.x) < HALF_W && abs(c->y - new.y) < HALF_H) {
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

static float match_half(const uint8_t *cell, const int16_t *shape) {
    int32_t product = 0;
    uint32_t sum = 0, squares = 0;
    for (int y = 0; y < HALF_H; y++)
        for (int x = 0; x < HALF_ROW; x++)
            product += cell[y * (HALF_WIDTH + HALF_ROW) + x] * shape[y * HALF_ROW + x];
    for (int y = 0; y < HALF_H; y++)
        for (int x = 0; x < HALF_W; x++) {
            const int v = cell[y * (HALF_WIDTH + HALF_ROW) + x];
            sum += v, squares += v * v;
        }
    return product * scale_of(sum, squares, HALF_W * HALF_H);
}

static void shrink(const uint8_t *in, int in_row, uint8_t *out, int out_row, int width, int height) {
    for (int y = 0; y < height; y++) {
        const uint8_t *p = &in[2 * y * in_row];
        for (int x = 0; x < width; x++)
            out[y * out_row + x] = (p[2 * x] + p[2 * x + 1] + p[2 * x + in_row] + p[2 * x + in_row + 1] + 2) >> 2;
    }
}

// Everything that looks like V, A or mAh: first in a small picture, then the likely ones in a bigger one
static void find_symbols(const uint8_t *picture, candidates_t list[OSD_FONTS][SYMBOLS]) {
    static uint8_t half[HALF_HEIGHT][HALF_WIDTH + HALF_ROW], quarter[QUARTER_HEIGHT][QUARTER_WIDTH + QUARTER_ROW];
    const osd_shapes_t *fonts[OSD_FONTS];

    for (int f = 0; f < OSD_FONTS; f++)
        fonts[f] = osd_shapes(f, is_pal, is_narrow);
    shrink(picture, OSD_WIDTH, half[0], sizeof(half[0]), HALF_WIDTH, HALF_HEIGHT);
    shrink(half[0], sizeof(half[0]), quarter[0], sizeof(quarter[0]), QUARTER_WIDTH, QUARTER_HEIGHT);

    for (int y = 1; y + QUARTER_H < QUARTER_HEIGHT && !cancelled; y++)
        for (int x = lroundf(pitch / 2); x + QUARTER_W < QUARTER_WIDTH; x++) {
            int16_t cell[QUARTER_H * QUARTER_ROW];
            int32_t sum = 0, squares = 0;
            for (int j = 0; j < QUARTER_H; j++)
                for (int i = 0; i < QUARTER_ROW; i++)
                    cell[j * QUARTER_ROW + i] = quarter[y + j][x + i];
            for (int j = 0; j < QUARTER_H; j++)
                for (int i = 0; i < QUARTER_W; i++) {
                    const int v = cell[j * QUARTER_ROW + i];
                    sum += v, squares += v * v;
                }
            const float spread = squares - (float)sum * sum / (QUARTER_H * QUARTER_W);
            if (spread < MIN_CONTRAST * MIN_CONTRAST * QUARTER_H * QUARTER_W)
                continue;
            const int32_t least = MIN_ROUGH * SHAPE_SCALE * sqrtf(spread);
            for (int n = 0; n < SYMBOLS * OSD_FONTS; n++) {
                const int f = n / SYMBOLS, k = n % SYMBOLS;
                int32_t match = 0;
                for (int i = 0; i < QUARTER_H * QUARTER_ROW; i++)
                    match += cell[i] * fonts[f]->quarter[k][i];
                if (match < least)
                    continue;
                for (int i = 0; i < 9; i++) {
                    const int cx = 2 * x - i % 3 + 1, cy = 2 * y + i / 3 - 1;
                    const float better = match_half(&half[cy][cx], fonts[f]->half[k]);
                    if (better > MIN_HALF)
                        add_candidate(&list[f][k], (candidate_t){better, cx + HALF_W / 2, cy + HALF_H / 2});
                }
            }
        }
}

// The best number in front of one of the symbols, returns its match or 0
static float find_number(const uint8_t *picture, const osd_shapes_t *s, const candidates_t *list, int symbol, place_t *place) {
    float best = 0, volts = 0;
    for (int i = 0; i < list->count; i++) {
        match_t m = best_match(picture, s, VOLT, MAH, 2 * list->c[i].x, 2 * list->c[i].y, DRIFT, false);
        if (m.match < MIN_MATCH)
            m = best_match(picture, s, VOLT, MAH, 2 * list->c[i].x, 2 * list->c[i].y, DRIFT, true);
        if (m.match < MIN_ANY || m.glyph != symbol)
            continue;
        const place_t at = {m.x, m.y};
        const number_t n = read_number(picture, s, symbol, at, NEAR);
        if (n.value < (symbol == MAH ? LEAST_MAH : 0) || n.has_dot == (symbol == MAH) || n.match < MIN_FOUND)
            continue;
        // the voltage of the whole battery instead of one cell, if there are both
        if (symbol == VOLT ? n.value > volts + .02f : n.match > best) {
            best = n.match, *place = at;
            volts = n.value;
        }
    }
    return best;
}

static bool is_close(place_t a, place_t b) {
    return abs(a.x - b.x) <= DRIFT && abs(a.y - b.y) <= DRIFT;
}

static bool is_same(const layout_t *a, const layout_t *b) {
    for (int i = 0; i < SYMBOLS; i++)
        if (!a->at[i].x != !b->at[i].x || !is_close(a->at[i], b->at[i]))
            return false;
    return a->font == b->font;
}

// All numbers in the same font, twice in the same place
static void search(const uint8_t *picture) {
    candidates_t list[OSD_FONTS][SYMBOLS] = {0};
    layout_t best = {.font = -1};
    float most = 0;

    find_symbols(picture, list);
    for (int f = 0; f < OSD_FONTS && !cancelled; f++) {
        const osd_shapes_t *s = osd_shapes(f, is_pal, is_narrow);
        layout_t l = {.font = f};
        const float volts = find_number(picture, s, &list[f][0], VOLT, &l.at[0]);
        const float amps = find_number(picture, s, &list[f][1], AMP, &l.at[1]);
        const float mah = find_number(picture, s, &list[f][2], MAH, &l.at[2]);
        if (volts > 0 && amps + mah > 0 && volts + amps + mah > most)
            best = l, most = volts + amps + mah;
    }
    if (best.font < 0 || cancelled)
        return;
    const bool again = is_same(&best, &last_found);
    last_found = best;
    if (!again)
        return;
    if (!has_layout || is_doubtful()) {
        layout = best;
        has_layout = true;
        good = bad = 0;
    } else if (best.font == layout.font && is_close(best.at[0], layout.at[0])) {
        for (int i = 1; i < SYMBOLS; i++)
            if (!layout.at[i].x)
                layout.at[i] = best.at[i];
    }
}

// ---------------------------------------------------------------- reading

static float read_place(const uint8_t *picture, int symbol, int reach) {
    place_t *p = &layout.at[symbol - VOLT];
    if (!p->x)
        return -1;
    const number_t n = read_number(picture, osd_shapes(layout.font, is_pal, is_narrow), symbol, *p, reach);
    if (n.value >= 0) { // follows slowly, a single picture can be shifted
        p->x += (n.exact.x > p->x) - (n.exact.x < p->x);
        p->y += (n.exact.y > p->y) - (n.exact.y < p->y);
    }
    return n.value;
}

osd_numbers_t osd_digits_read(const uint8_t *picture) {
    if (is_searching() && pause-- <= 0) {
        search(picture);
        pause = !has_layout || is_doubtful() ? SEARCH_PAUSE : MORE_PAUSE;
    }
    if (!has_layout)
        return (osd_numbers_t){-1, -1, -1};
    // the picture can be some pixels further than in the last recording
    const int reach = good < SURE ? 2 * DRIFT : DRIFT;
    const osd_numbers_t n = {read_place(picture, VOLT, reach), read_place(picture, AMP, reach), read_place(picture, MAH, reach)};

    // numbers that stay the same can be from the page after landing
    if (n.volts < 0 || (n.amps < 0 && n.mah < 0)) {
        bad++;
        return n;
    }
    if (n.amps >= 0 && n.amps != last_amps)
        good++, last_amps = n.amps;
    if (n.mah >= 0) {
        if (last_mah >= 0 && n.mah > last_mah && n.mah <= last_mah + MAH_STEP)
            good += MAH_GOOD;
        last_mah = n.mah;
    }
    return n;
}
