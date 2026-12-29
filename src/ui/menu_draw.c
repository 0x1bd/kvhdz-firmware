#include "ui/menu_draw.h"

#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "ui/menu_font.h"
#include "ui/ui_porting.h"

#define SW 1280
#define SH 720
#define TW 32
#define TH 24
#define TX (SW / TW)
#define TY (SH / TH)

#define TEXT_MAX 48

LV_IMG_DECLARE(img_logo);

static uint32_t buf[SW * SH];
static uint32_t background = 0xFF000000;
static bool over_video = false;
uint32_t draw_accent = DRAW_RED;

void draw_background(uint32_t color) {
    background = 0xFF000000 | color;
}

void draw_over_video(bool on) {
    over_video = on;
}

typedef enum { NONE,
               BAR,
               SLAB,
               TEXT,
               BOX,
               IMAGE,
               LOGO } kind_t;
typedef struct {
    int kind, x, y, w, h;
    uint32_t color;
    int alpha, size, fx, base;
    int fy, fw, fh;
    char text[TEXT_MAX];
    const uint32_t *pixels;
} item_t;
#define MAX_ITEMS 240
static item_t items[2][MAX_ITEMS];
static int cur_list = 0;
static uint8_t dirty[TY][TX];

static void mark(int x, int y, int w, int h) {
    int x2 = x + w, y2 = y + h;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x2 > SW)
        x2 = SW;
    if (y2 > SH)
        y2 = SH;
    if (x2 <= x || y2 <= y)
        return;
    for (int j = y / TH; j <= (y2 - 1) / TH; j++)
        memset(&dirty[j][x / TW], 1, (x2 - 1) / TW - x / TW + 1);
}

static inline uint32_t blend(uint32_t bg, uint32_t fg, uint32_t a) {
    uint32_t rb = ((bg & 0xFF00FF) * (256 - a) + (fg & 0xFF00FF) * a) >> 8;
    uint32_t gr = ((bg & 0x00FF00) * (256 - a) + (fg & 0x00FF00) * a) >> 8;
    return 0xFF000000 | (rb & 0xFF00FF) | (gr & 0x00FF00);
}

uint32_t draw_mix(uint32_t bg, uint32_t fg, float amount) {
    return blend(bg, fg, (uint32_t)(amount * 256)) & 0xFFFFFF;
}

static const menu_font_t *font_of(float size) {
    const menu_font_t *best = &menu_font_sizes[0];
    for (int i = 0; i < menu_font_size_num; i++)
        if (fabsf(menu_font_sizes[i].size - size) < fabsf(best->size - size))
            best = &menu_font_sizes[i];
    return best;
}

static const menu_glyph_t *glyph_of(const menu_font_t *f, uint8_t c) {
    const menu_glyph_t *g = &menu_glyphs[f->first];
    if (f->num == 95)
        return (c >= 32 && c < 127) ? &g[c - 32] : g;
    for (int i = 0; i < f->num; i++)
        if (g[i].ch == c)
            return &g[i];
    return NULL;
}

static void unpack_row(uint8_t *line, const menu_glyph_t *g, int row) {
    const int stride = (g->w + 1) / 2;
    const uint8_t *src = &menu_font_data[g->offset + row * stride];
    if (row < 0 || row >= g->h) {
        memset(line, 0, stride * 2);
        return;
    }
    for (int i = 0; i < stride; i++) {
        line[i * 2] = src[i] >> 4;
        line[i * 2 + 1] = src[i] & 15;
    }
}

// Moving text has any size and sits between the pixels. fw is the size, fx and fy the start of the baseline, all in 1/16 px.
static void draw_moving_text(const item_t *it, int x1, int y1, int x2, int y2) {
    const menu_font_t *f = font_of(it->size);
    const uint32_t c = 0xFF000000 | it->color;
    const float zoom = it->fw / 16.f / it->size;
    const int step = (it->size << 20) / it->fw; // 1/65536 px of the font for each pixel
    int pen = 0;

    for (const char *t = it->text; *t; t++) {
        const menu_glyph_t *g = glyph_of(f, *t);
        if (!g)
            continue;
        const float gx = it->fx / 16.f + ((pen >> 4) + g->x) * zoom, gy = it->fy / 16.f + g->y * zoom;
        pen += g->advance;
        const int left = (int)floorf(gx - .5f), top_row = (int)floorf(gy - .5f);
        const int a1 = LV_MAX(x1, left), a2 = LV_MIN(x2, (int)ceilf(gx + g->w * zoom + .5f));
        const int b1 = LV_MAX(y1, top_row), b2 = LV_MIN(y2, (int)ceilf(gy + g->h * zoom + .5f));
        if (a1 >= a2 || b1 >= b2)
            continue;

        // three empty pixels on both sides
        uint8_t rows[2][256], line[264] = {0};
        const int u1 = (int)lroundf(((left + .5f - gx) / zoom + 2.5f) * 65536) + (a1 - left) * step, width = (g->w + 1) & ~1;
        int v = (int)lroundf(((top_row + .5f - gy) / zoom - .5f) * 65536) + (b1 - top_row) * step, have = -100;

        for (int y = b1; y < b2; y++, v += step) {
            const int top = v >> 16, low = (v >> 12) & 15, high = 16 - low;
            if (have != top) {
                if (have != top - 1)
                    unpack_row(rows[top & 1], g, top);
                unpack_row(rows[(top + 1) & 1], g, top + 1);
                have = top;
            }
            const uint8_t *restrict r1 = rows[top & 1], *restrict r2 = rows[(top + 1) & 1];
            uint8_t *restrict mixed = &line[3];
            for (int i = 0; i < width; i++)
                mixed[i] = r1[i] * high + r2[i] * low;

            uint16_t alpha[SW];
            uint32_t *restrict out = &buf[y * SW + a1];
            for (int n = 0, u = u1; n < a2 - a1; n++, u += step) {
                const uint32_t right = (u >> 12) & 15;
                alpha[n] = (((line[u >> 16] * (16 - right) + line[(u >> 16) + 1] * right) * 1093 >> 14) * it->alpha) >> 8;
            }
            for (int n = 0; n < a2 - a1; n++)
                out[n] = blend(out[n], c, alpha[n]);
        }
    }
}

// edge of the slab
static const float ey[4] = {0, 52, 56, 112}, ex[4] = {34, 14, 44, 0};

static void draw_item(const item_t *it, int cx, int cy, int cx2, int cy2) {
    int x1 = LV_MAX(cx, it->x), y1 = LV_MAX(cy, it->y), x2 = LV_MIN(cx2, it->x + it->w), y2 = LV_MIN(cy2, it->y + it->h);
    if (it->kind == NONE || x1 >= x2 || y1 >= y2)
        return;
    const uint32_t c = 0xFF000000 | it->color;
    if (it->kind == BAR) {
        const float w = it->fw / 32.f, h = it->fh / 32.f, mx = it->fx / 16.f + w, my = it->fy / 16.f + h, r = fminf(w, h);
        for (int y = y1; y < y2; y++) {
            const float dy = fabsf(y + .5f - my) - (h - r);
            for (int x = x1; x < x2; x++) {
                const float dx = fabsf(x + .5f - mx) - (w - r);
                const float d = (dx > 0 && dy > 0 ? sqrtf(dx * dx + dy * dy) : fmaxf(dx, dy)) - r, a = .5f - d;
                if (a <= 0)
                    continue;
                buf[y * SW + x] = a >= 1 ? c : blend(buf[y * SW + x], c, (uint32_t)(a * 256));
            }
        }
    } else if (it->kind == SLAB) {
        for (int y = y1; y < y2; y++) {
            float e[2];
            for (int k = 0; k < 2; k++) {
                float v = y - it->y + k;
                int s = v < 52 ? 0 : v < 56 ? 1
                                            : 2;
                e[k] = it->fx / 16.f + ex[s] + (ex[s + 1] - ex[s]) * (v - ey[s]) / (ey[s + 1] - ey[s]);
            }
            float lo = fminf(e[0], e[1]), hi = fmaxf(e[0], e[1]) + 1;
            uint32_t *row = &buf[y * SW];
            for (int x = LV_MAX(x1, (int)lo); x < x2 && x <= (int)hi; x++) {
                float a = (x + 1 - lo) / (hi - lo);
                if (a > 0)
                    row[x] = blend(row[x], c, a >= 1 ? 256 : (uint32_t)(a * 256));
            }
            for (int x = LV_MAX(x1, (int)hi + 1); x < x2; x++)
                row[x] = c;
        }
    } else if (it->kind == BOX) {
        for (int y = y1; y < y2; y++)
            for (int x = x1; x < x2; x++)
                buf[y * SW + x] = c;
    } else if (it->kind == IMAGE) {
        for (int y = y1; y < y2; y++) {
            const uint32_t *src = &it->pixels[(y - it->y) * it->w + x1 - it->x];
            uint32_t *row = &buf[y * SW];
            if (it->alpha >= 256)
                memcpy(&row[x1], src, (x2 - x1) * 4);
            else
                for (int x = x1; x < x2; x++)
                    row[x] = blend(0, *src++, it->alpha);
        }
    } else if (it->kind == LOGO) {
        for (int y = y1; y < y2; y++)
            for (int x = x1; x < x2; x++) {
                const uint8_t *p = &img_logo.data[((y - it->y) * it->w + x - it->x) * 4];
                if (p[0] <= 19 && p[1] <= 19 && p[2] <= 19)
                    continue;
                const int gray = LV_MIN(p[0], p[1]), red = LV_MAX(0, p[2] - gray);
                uint32_t color = p[2] << 16 | p[1] << 8 | p[0];
                if (it->color != DRAW_RED && red >= 24)
                    color = blend(gray * 0x010101, it->color, LV_MIN(256, red * 256 / 0xE5));
                buf[y * SW + x] = it->alpha < 256 ? blend(background, color, it->alpha) : 0xFF000000 | color;
            }
    } else if (it->fw != it->size * 16 || it->fx % 16 || it->fy % 16) {
        draw_moving_text(it, x1, y1, x2, y2);
    } else {
        const menu_font_t *f = font_of(it->size);
        int pen = it->fx;
        for (const char *t = it->text; *t; t++) {
            const menu_glyph_t *g = glyph_of(f, *t);
            if (!g)
                continue;
            int gx = (pen >> 4) + g->x, gy = it->fy / 16 + g->y, stride = (g->w + 1) / 2;
            pen += g->advance;
            int a1 = LV_MAX(x1, gx), a2 = LV_MIN(x2, gx + g->w), b1 = LV_MAX(y1, gy), b2 = LV_MIN(y2, gy + g->h);
            for (int y = b1; y < b2; y++) {
                const uint8_t *src = &menu_font_data[g->offset + (y - gy) * stride];
                uint32_t *row = &buf[y * SW];
                for (int x = a1; x < a2; x++) {
                    int i = x - gx, v = (i & 1) ? src[i >> 1] & 15 : src[i >> 1] >> 4;
                    if (!v)
                        continue;
                    int a = v * it->alpha / 15;
                    row[x] = a >= 256 ? c : blend(row[x], c, a);
                }
            }
        }
    }
}

static int slot;
static item_t *put(int kind, int x, int y, int w, int h, uint32_t color) {
    static item_t dummy;
    item_t *i = slot < MAX_ITEMS ? &items[cur_list][slot++] : &dummy;
    memset(i, 0, sizeof(*i));
    i->kind = kind, i->x = x, i->y = y, i->w = w, i->h = h, i->color = color, i->alpha = 256;
    return i;
}
void draw_slot(int s) {
    if (!s)
        slot = 0;
    while (slot < s)
        put(NONE, 0, 0, 0, 0, 0);
}
static int text_width(const menu_font_t *f, const char *t) {
    int w = 0;
    for (; *t; t++) {
        const menu_glyph_t *g = glyph_of(f, *t);
        if (g)
            w += g->advance;
    }
    return w / 16 + 1;
}

int draw_text_width(const char *t, int size) {
    return text_width(font_of(size), t);
}

void draw_text(float x, float y, float size, uint32_t color, bool right, float alpha, const char *fmt, ...) {
    char t[TEXT_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof(t), fmt, ap);
    va_end(ap);
    const menu_font_t *f = font_of(size);
    const float zoom = size / f->size, w = text_width(f, t) * zoom, left = right ? x - w : x;
    const int x1 = (int)floorf(left) - 1, y1 = (int)floorf(y - size) - 1;
    item_t *i = put(alpha <= .02f ? NONE : TEXT, x1, y1, (int)ceilf(w) + 4, (int)ceilf(size * 4 / 3) + 3, color);
    i->size = f->size, i->alpha = (int)(LV_CLAMP(0, alpha, 1) * 256);
    i->fw = (int)lroundf(size * 16), i->fx = (int)lroundf(left * 16), i->fy = (int)lroundf(y * 16);
    snprintf(i->text, sizeof(i->text), "%s", t);
}
void draw_text_outlined(int x, int y, int size, uint32_t color, bool right, const char *text) {
    for (int i = 0; i < 4; i++)
        draw_text(x + (i & 1 ? 2 : -2), y + (i & 2 ? 2 : -2), size, 0, right, 1, "%s", text);
    draw_text(x, y, size, color, right, 1, "%s", text);
}
void draw_bar(float mid, float top, float bottom, float w, uint32_t c) {
    const float x = mid - w / 2;
    const int x1 = (int)floorf(x) - 1, y1 = (int)floorf(top) - 1;
    item_t *i = put(bottom - top < 1 ? NONE : BAR, x1, y1, (int)ceilf(x + w) + 1 - x1, (int)ceilf(bottom) + 1 - y1, c);
    i->fx = (int)lroundf(x * 16), i->fy = (int)lroundf(top * 16), i->fw = (int)lroundf(w * 16), i->fh = (int)lroundf((bottom - top) * 16);
}

void draw_slab(float x, int y) {
    item_t *i = put(SLAB, (int)x - 1, y, SW - (int)x + 1, DRAW_SLAB_H, draw_accent);
    i->fx = (int)(x * 16);
}

void draw_box(int x, int y, int w, int h, uint32_t color) {
    put(BOX, x, y, w, h, color);
}

void draw_image(const uint32_t *pixels, int serial, int x, int y, int w, int h, float light) {
    item_t *i = put(IMAGE, x, y, w, h, 0);
    i->pixels = pixels, i->base = serial, i->alpha = (int)(LV_CLAMP(0, light, 1) * 256);
}

void draw_logo(void) {
    put(LOGO, 24, 16, img_logo.header.w, img_logo.header.h, draw_accent);
}

float draw_text_fit(const char *text, float size, int width) {
    int most = 92;
    while (most > 40 && draw_text_width(text, most) > width)
        most -= 4;
    return fminf(size, most);
}

typedef struct {
    int x1, y1, x2, y2;
} area_t;

static area_t areas[TX * TY];
static int area_count;
static atomic_int next_area;
static const item_t *drawn_items;

static void draw_areas(void) {
    for (int i; (i = atomic_fetch_add(&next_area, 1)) < area_count;) {
        const area_t a = areas[i];
        for (int y = a.y1; y < a.y2; y++)
            for (uint32_t *p = &buf[y * SW + a.x1], *e = p + a.x2 - a.x1; p < e; p++)
                *p = over_video ? 0 : background;
        for (int k = 0; k < MAX_ITEMS; k++)
            draw_item(&drawn_items[k], a.x1, a.y1, a.x2, a.y2);
    }
}

static pthread_mutex_t helper_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t helper_changed = PTHREAD_COND_INITIALIZER;
static bool helper_busy;

static void *helper_thread(void *arg) {
    pthread_mutex_lock(&helper_mutex);
    for (;;) {
        while (!helper_busy)
            pthread_cond_wait(&helper_changed, &helper_mutex);
        pthread_mutex_unlock(&helper_mutex);
        draw_areas();
        pthread_mutex_lock(&helper_mutex);
        helper_busy = false;
        pthread_cond_broadcast(&helper_changed);
    }
    return NULL;
}

// the goggles have two cores
static void draw_areas_together(void) {
    static enum { NEW, RUNNING, FAILED } helper = NEW;
    pthread_t thread;

    if (helper == NEW)
        helper = pthread_create(&thread, NULL, helper_thread, NULL) ? FAILED : RUNNING;
    atomic_store(&next_area, 0);
    if (helper == FAILED || area_count < 2) {
        draw_areas();
        return;
    }
    pthread_mutex_lock(&helper_mutex);
    helper_busy = true;
    pthread_cond_broadcast(&helper_changed);
    pthread_mutex_unlock(&helper_mutex);
    draw_areas();
    pthread_mutex_lock(&helper_mutex);
    while (helper_busy)
        pthread_cond_wait(&helper_changed, &helper_mutex);
    pthread_mutex_unlock(&helper_mutex);
}

void draw_commit(bool all, int top, int bottom) {
    item_t *n = items[cur_list], *o = items[!cur_list];
    draw_slot(MAX_ITEMS);
    memset(dirty, all, sizeof(dirty));
    for (int i = 0; i < MAX_ITEMS && !all; i++) {
        if (!memcmp(&n[i], &o[i], sizeof(item_t)))
            continue;
        if (n[i].kind == SLAB && o[i].kind == SLAB && n[i].y == o[i].y && n[i].color == o[i].color) {
            int a = LV_MIN(n[i].x, o[i].x), b = LV_MAX(n[i].x, o[i].x);
            mark(a, n[i].y, b - a + 50, n[i].h);
            continue;
        }
        if (n[i].kind)
            mark(n[i].x, n[i].y, n[i].w, n[i].h);
        if (o[i].kind)
            mark(o[i].x, o[i].y, o[i].w, o[i].h);
    }
    const int rows = bottom / TH;
    area_count = 0;
    for (int j = top / TH; j < rows; j++)
        for (int i = 0; i < TX; i++) {
            if (!dirty[j][i])
                continue;
            int i2 = i, j2 = j;
            while (i2 < TX && dirty[j][i2])
                i2++;
            for (j2 = j + 1; j2 < rows && j2 < j + 3; j2++) // small enough to share
                if (memchr(&dirty[j2][i], 0, i2 - i))
                    break;
            for (int k = j; k < j2; k++)
                memset(&dirty[k][i], 0, i2 - i);
            areas[area_count++] = (area_t){i * TW, j * TH, i2 * TW, j2 * TH};
            ui_changed(i * TW, j * TH, (i2 - i) * TW, (j2 - j) * TH);
        }
    drawn_items = n;
    draw_areas_together();
    if (area_count)
        ui_flush(buf, top, bottom);
    cur_list = !cur_list;
    slot = 0;
}

void draw_to(uint32_t *pixels, int x, int y, int w, int h, uint32_t color) {
    draw_slot(MAX_ITEMS);
    for (int j = 0; j < h; j++)
        memcpy(&pixels[j * w], &buf[(y + j) * SW + x], w * 4);
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            buf[j * SW + i] = 0xFF000000 | color;
    for (int k = 0; k < MAX_ITEMS; k++)
        draw_item(&items[cur_list][k], x, y, x + w, y + h);
    for (int j = 0; j < h; j++) {
        uint32_t kept[SW], *row = &buf[(y + j) * SW + x];
        memcpy(kept, &pixels[j * w], w * 4);
        memcpy(&pixels[j * w], row, w * 4);
        memcpy(row, kept, w * 4);
    }
    slot = 0;
}

// One lightning cut for both halves
#define SPLIT_LINE 9
#define SPLIT_WAY  800

static float cut_at(float y, float *slope) {
    static const float cy[4] = {-40, 346, 374, 760}, cx[4] = {733, 555, 735, 560};
    const int i = y < cy[1] ? 0 : y < cy[2] ? 1
                                            : 2;
    const float s = (cx[i + 1] - cx[i]) / (cy[i + 1] - cy[i]);
    *slope = fmaxf(1, fabsf(s));
    return cx[i] + (y - cy[i]) * s;
}

void draw_split_even(float open) {
    static uint32_t o[SW];
    const int way = lroundf(open * open * SPLIT_WAY);
    for (int y = 0; y < SH; y++) {
        const uint32_t *from = &buf[y * SW];
        float slope;
        const float cut = cut_at(y + .5f, &slope), left = cut - way, right = cut + way, line = SPLIT_LINE * slope * fminf(1, open * 6);
        const int a1 = LV_CLAMP(0, (int)floorf(left - line - slope), SW), a2 = LV_CLAMP(0, (int)ceilf(left), SW);
        const int b1 = LV_CLAMP(a2, (int)floorf(right), SW), b2 = LV_CLAMP(b1, (int)ceilf(right + line + slope), SW);

        memcpy(o, from + way, LV_MIN(a1, SW - way) * 4);
        for (int x = a1; x < a2; x++)
            o[x] = blend(from[LV_MIN(x + way, SW - 1)], draw_accent, LV_CLAMP(0, (x + .5f - left + line) / slope + .5f, 1) * 256);
        for (int x = a2; x < b1; x++)
            o[x] = 0xFF000000;
        for (int x = b1; x < b2; x++)
            o[x] = blend(from[LV_MAX(x - way, 0)], draw_accent, LV_CLAMP(0, (right + line - x - .5f) / slope + .5f, 1) * 256);
        if (b2 < SW)
            memcpy(o + b2, from + b2 - way, (SW - b2) * 4);
        ui_flush_row(o, y);
    }
    ui_flush_rows_end();
}

static item_t kept[MAX_ITEMS];

void draw_keep(void) {
    memcpy(kept, items[!cur_list], sizeof(kept));
}

void draw_bar_out(float open) {
    const float light = LV_MAX(0, 1 - open * 1.8f);
    const item_t *slab = NULL;
    for (int i = 0; i < MAX_ITEMS && !slab; i++)
        if (kept[i].kind == SLAB)
            slab = &kept[i];
    const int way = lroundf(open * open * (SW - (slab ? slab->x : 0)));

    memcpy(items[cur_list], kept, sizeof(kept));
    slot = MAX_ITEMS;
    for (int i = 0; i < MAX_ITEMS; i++) {
        item_t *it = &items[cur_list][i];
        const int middle = it->y + it->h / 2;
        const bool on_slab = slab && it->kind == TEXT && middle >= slab->y && middle < slab->y + slab->h && it->x + it->w > slab->x + 40;
        if (it->kind == SLAB || on_slab) {
            it->x += way, it->fx += way * 16;
        } else {
            it->alpha *= light;
            if (it->kind == BAR || it->kind == BOX)
                it->color = draw_mix(background, it->color, light);
        }
    }
    draw_commit(false, 0, SH);
}

void draw_split(float q) {
    static const float ly[4] = {0, 384, 420, 720}, lx[4] = {717, 462, 633, 575}, ry[4] = {0, 288, 312, 720}, rx[4] = {712, 652, 832, 582};
    const int sh = (int)(q * 900);
    static uint32_t o[SW];
    int a = 0, b = 0;
    for (int y = 0; y < SH; y++) {
        while (y >= ly[a + 1])
            a++;
        while (y >= ry[b + 1])
            b++;
        int l = (int)(lx[a] + (lx[a + 1] - lx[a]) * (y - ly[a]) / (ly[a + 1] - ly[a])), r = (int)(rx[b] + (rx[b + 1] - rx[b]) * (y - ry[b]) / (ry[b + 1] - ry[b]));
        int le = LV_MAX(0, l - sh), rs = LV_MIN(SW, r + sh);

        if (rs < le)
            rs = le;
        memcpy(o, &buf[y * SW + l - le], le * 4);
        for (int x = le; x < rs; x++)
            o[x] = 0xFF000000;
        if (rs < SW)
            memcpy(o + rs, &buf[y * SW + rs - LV_MIN(sh, rs)], (SW - rs) * 4);
        for (int x = LV_MAX(0, le - 10); x < le; x++)
            o[x] = 0xFF000000 | DRAW_LIGHT;
        for (int x = rs; x < LV_MIN(SW, rs + 10); x++)
            o[x] = 0xFF000000 | draw_accent;
        ui_flush_row(o, y);
    }
    ui_flush_rows_end();
}
