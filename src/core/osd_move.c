#include "core/osd_move.h"

#include <fcntl.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

#include "ui/menu_draw.h"
#include "ui/menu_hud.h"
#include "ui/page_common.h"

#define W        1280
#define H        720
#define MARGIN   8   // left and right
#define PICTURE  160 // where a 4:3 picture starts
#define GAP      26  // between two elements
#define STEP     8
#define STEP_BIG 40
#define FAST_MS  45
#define ALL      (-1)
#define ARROW    24
#define LINE     2

typedef enum {
    CHOOSE,
    SIDEWAYS,
    UPRIGHT,
} step_t;

static bool on;
static step_t step;
static int chosen; // element or ALL
static osd_place_t before[OSD_GOGGLE_NUM];
static setting_osd_goggle_element_position_t row_before;

static osd_box_t box[OSD_GOGGLE_NUM]; // what is shown
static int count;
static int gap = GAP;
static int offset; // of the row, its position is saved without it

static lv_obj_t *arrow[2][4], *line[2][2];
static uint32_t arrow_pixels[4][ARROW * ARROW * 9 / 4];
static lv_img_dsc_t arrow_picture[4];

static int mode(void) {
    return g_setting.osd.embedded_mode == EMBEDDED_16x9;
}

static osd_place_t *places(void) {
    return g_setting.osd.place[mode()];
}

static setting_osd_goggle_element_position_t *row(void) {
    return mode() ? &g_setting.osd.row.mode_16_9 : &g_setting.osd.row.mode_4_3;
}

static bool nothing_moved(void) {
    for (int i = 0; i < OSD_GOGGLE_NUM; i++)
        if (places()[i].align != OSD_ALIGN_ROW)
            return false;
    return true;
}

static const osd_box_t *hit(const osd_box_t *b, const osd_box_t *const *placed, int n, int gap) {
    for (int i = 0; i < n; i++) {
        const osd_box_t *p = placed[i];
        if (b->x < p->x + p->w + gap && p->x < b->x + b->w + gap && b->y < p->y + p->h && p->y < b->y + b->h)
            return p;
    }
    return NULL;
}

static bool is_moving(int element) {
    return step != CHOOSE && osd_move_is_at(element);
}

// Longer texts and a bigger size push the others away from their side
static int make_room(osd_box_t *boxes, int n, const osd_box_t **placed, int done) {
    static const osd_align_t order[] = {OSD_ALIGN_MIDDLE, OSD_ALIGN_RIGHT, OSD_ALIGN_LEFT};
    for (int k = 0; k < 3; k++) {
        const int side = order[k] == OSD_ALIGN_RIGHT ? -1 : 1;
        bool used[OSD_GOGGLE_NUM] = {false};
        for (;;) {
            const osd_box_t *p;
            int next = -1;
            for (int i = 0; i < n; i++)
                if (!used[i] && places()[boxes[i].element].align == order[k] && !is_moving(boxes[i].element) &&
                    (next < 0 || (boxes[i].x - boxes[next].x) * side < 0))
                    next = i;
            if (next < 0)
                break;
            used[next] = true;
            osd_box_t *b = &boxes[next];
            for (int tries = 0; tries < OSD_GOGGLE_NUM && (p = hit(b, placed, done, gap / 3)); tries++)
                b->x = side > 0 ? p->x + p->w + gap : p->x - gap - b->w;
            b->x = LV_CLAMP(MARGIN, b->x, W - MARGIN - b->w);
            placed[done++] = b;
        }
    }
    return done;
}

void osd_place_all(osd_box_t *boxes, int n, float scale, int row_offset) {
    const osd_box_t *placed[OSD_GOGGLE_NUM], *p;
    int done = 0, width = 0, normal = 0;
    gap = lroundf(GAP * scale);
    offset = row_offset;
    while (normal < n && !boxes[normal].extra)
        normal++;

    for (int i = 0; i < n; i++) {
        osd_box_t *b = &boxes[i];
        const osd_place_t *at = &places()[b->element];
        if (at->align == OSD_ALIGN_ROW) {
            width += b->extra ? 0 : b->w + gap;
            continue;
        }
        const int left = at->align == OSD_ALIGN_LEFT ? 0 : at->align == OSD_ALIGN_MIDDLE ? b->w / 2
                                                                                         : b->w;
        b->x = LV_CLAMP(MARGIN, at->x - left, W - MARGIN - b->w);
        b->y = LV_CLAMP(0, at->y, H - b->h);
    }
    done = make_room(boxes, normal, placed, 0);

    // one row, and more below or above if it is full
    const int start = LV_CLAMP(MARGIN, row()->x + offset, LV_MAX(MARGIN, W - MARGIN - width + gap));
    const int down = row()->y < H / 2 ? 1 : -1;
    int x = start, y = row()->y + offset;
    for (int i = 0; i < n; i++) {
        osd_box_t *b = &boxes[i];
        if (i == normal)
            done = make_room(b, n - i, placed, done);
        if (places()[b->element].align != OSD_ALIGN_ROW)
            continue;
        y = LV_CLAMP(0, y, H - b->h);
        b->x = x, b->y = y;
        for (int tries = 0; tries < 100; tries++) {
            if (b->x + b->w > W - MARGIN)
                b->x = MARGIN, b->y += down * b->h;
            else if ((p = hit(b, placed, done, gap)))
                b->x = p->x + p->w + gap;
            else
                break;
        }
        x = b->x + b->w + gap, y = b->y;
        placed[done++] = b;
    }
}

bool osd_is_moved(int element) {
    return places()[element].align != OSD_ALIGN_ROW;
}

bool osd_move_is_on(void) {
    return on;
}

bool osd_move_is_at(int element) {
    return on && (chosen == ALL || chosen == element);
}

static void save(void) {
    settings_put_osd_places();
    settings_put_osd_element_pos_x(&g_setting.osd.row, "row");
    settings_put_osd_element_pos_y(&g_setting.osd.row, "row");
    const int file = open(SETTING_INI, O_RDONLY); // the power can be cut right after it
    if (file >= 0) {
        fsync(file);
        close(file);
    }
}

void osd_move_reset(void) {
    memset(g_setting.osd.place, 0, sizeof(g_setting.osd.place));
    g_setting.osd.row = g_setting_defaults.osd.row;
    save();
}

void osd_move_start(void) {
    on = true;
    step = CHOOSE;
    chosen = ALL;
    count = 0;
}

// The chosen element, or a box around all of them
static bool chosen_box(osd_box_t *b) {
    bool found = false;
    for (int i = 0; i < count; i++) {
        const osd_box_t *o = &box[i];
        if (chosen != ALL && chosen != o->element)
            continue;
        if (!found) {
            *b = *o;
        } else {
            const int right = LV_MAX(b->x + b->w, o->x + o->w), bottom = LV_MAX(b->y + b->h, o->y + o->h);
            b->x = LV_MIN(b->x, o->x), b->y = LV_MIN(b->y, o->y);
            b->w = right - b->x, b->h = bottom - b->y;
        }
        found = true;
    }
    return found;
}

#define MAX_STOPS (4 + 5 * OSD_GOGGLE_NUM)

typedef struct {
    int at;   // left or top side of the element
    int line; // what it is in line with, -1 = nothing to show
} stop_t;

static int find_stops(stop_t *s, const osd_box_t *b) {
    int n = 0;
    if (step == SIDEWAYS) {
        s[n++] = (stop_t){W / 2 - b->w / 2, W / 2};
        s[n++] = (stop_t){MARGIN, -1};
        s[n++] = (stop_t){W - MARGIN - b->w, -1};
        if (!mode()) {
            s[n++] = (stop_t){PICTURE + MARGIN, PICTURE};
            s[n++] = (stop_t){W - PICTURE - MARGIN - b->w, W - PICTURE};
        }
    } else {
        s[n++] = (stop_t){(H - b->h) / 2, H / 2};
        s[n++] = (stop_t){0, -1};
        s[n++] = (stop_t){H - b->h, -1};
    }
    for (int i = 0; i < count && chosen != ALL && n + 5 <= MAX_STOPS + 1; i++) {
        const osd_box_t *o = &box[i];
        if (o->element == chosen)
            continue;
        if (step == SIDEWAYS) {
            if (b->y < o->y + o->h && o->y < b->y + b->h) { // next to each other
                s[n++] = (stop_t){o->x + o->w + gap, -1};
                s[n++] = (stop_t){o->x - gap - b->w, -1};
                continue;
            }
            s[n++] = (stop_t){o->x, o->x};
            s[n++] = (stop_t){o->x + o->w - b->w, o->x + o->w};
            s[n++] = (stop_t){o->x + (o->w - b->w) / 2, o->x + o->w / 2};
        } else {
            s[n++] = (stop_t){o->y, o->y + o->h};
            s[n++] = (stop_t){o->y + o->h, -1};
            s[n++] = (stop_t){o->y - b->h, -1};
        }
    }
    return n;
}

// Stays where it is shown now, also the elements that are not moved
static void leave_row(void) {
    for (int i = 0; i < count; i++) {
        osd_place_t *p = &places()[box[i].element];
        if (p->align == OSD_ALIGN_ROW)
            *p = (osd_place_t){OSD_ALIGN_LEFT, box[i].x, box[i].y};
    }
}

// The ones that made room must not jump back
static void keep_shown(void) {
    for (int i = 0; i < count; i++) {
        osd_place_t *p = &places()[box[i].element];
        if (p->align != OSD_ALIGN_ROW)
            p->x = box[i].x + (p->align == OSD_ALIGN_LEFT ? 0 : p->align == OSD_ALIGN_MIDDLE ? box[i].w / 2
                                                                                             : box[i].w);
    }
}

static void move(int direction, bool fast) {
    static stop_t stops[MAX_STOPS + 1];
    osd_box_t b;
    if (!chosen_box(&b))
        return;

    const int size = fast ? STEP_BIG : STEP;
    const int from = step == SIDEWAYS ? b.x : b.y;
    const int lowest = step == SIDEWAYS ? MARGIN : 0;
    const int highest = step == SIDEWAYS ? W - MARGIN - b.w : H - b.h;
    int to = from + direction * size, nearest = size / 2 + 1;
    const int n = find_stops(stops, &b);
    const int aim = to;
    for (int i = 0; i < n; i++) {
        const int away = LV_ABS(stops[i].at - aim);
        if ((stops[i].at - from) * direction > 0 && away < nearest)
            nearest = away, to = stops[i].at;
    }
    to = LV_CLAMP(lowest, to, highest);
    const int dx = step == SIDEWAYS ? to - from : 0, dy = step == UPRIGHT ? to - from : 0;
    if (!dx && !dy)
        return;
    // before the boxes change
    const bool whole_row = chosen == ALL && nothing_moved();
    if (!whole_row)
        leave_row();
    for (int i = 0; i < count; i++) // the next turn can come before the next picture
        if (osd_move_is_at(box[i].element))
            box[i].x += dx, box[i].y += dy;

    if (whole_row) {
        *row() = (setting_osd_goggle_element_position_t){box[0].x - offset, box[0].y - offset};
        return;
    }
    if (chosen == ALL) {
        for (int i = 0; i < OSD_GOGGLE_NUM; i++)
            places()[i].x += dx, places()[i].y += dy;
        row()->x += dx, row()->y += dy;
        return;
    }
    const int x = b.x + dx, middle = x + b.w / 2;
    places()[chosen] = LV_ABS(middle - W / 2) <= 1 ? (osd_place_t){OSD_ALIGN_MIDDLE, W / 2, b.y + dy}
                       : middle < W / 2            ? (osd_place_t){OSD_ALIGN_LEFT, x, b.y + dy}
                                                   : (osd_place_t){OSD_ALIGN_RIGHT, x + b.w, b.y + dy};
}

static int by_place(const osd_box_t *a, const osd_box_t *b) {
    return a->y != b->y ? a->y - b->y : a->x - b->x;
}

// All of them first, then from the top left to the bottom right
static void choose(int direction) {
    int order[OSD_GOGGLE_NUM + 1] = {ALL}, now = 0;
    for (int i = 0; i < count; i++) {
        int k = i + 1;
        for (; k > 1; k--) {
            const osd_box_t *other = NULL;
            for (int j = 0; j < count; j++)
                if (box[j].element == order[k - 1])
                    other = &box[j];
            if (!other || by_place(other, &box[i]) <= 0)
                break;
            order[k] = order[k - 1];
        }
        order[k] = box[i].element;
    }
    for (int i = 0; i <= count; i++)
        if (order[i] == chosen)
            now = i;
    chosen = order[LV_CLAMP(0, now + direction, count)];
}

void osd_move_key(menu_key_t key) {
    static uint32_t turned_at;

    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV: {
        const int direction = key == MENU_KEY_NEXT ? 1 : -1;
        if (step == CHOOSE)
            choose(direction);
        else
            move(direction, lv_tick_elaps(turned_at) < FAST_MS);
        turned_at = lv_tick_get();
        break;
    }
    case MENU_KEY_PRESS:
        if (step == CHOOSE) {
            memcpy(before, places(), sizeof(before));
            row_before = *row();
            keep_shown();
            step = SIDEWAYS;
        } else {
            save();
            step = step == SIDEWAYS ? UPRIGHT : CHOOSE;
        }
        break;
    case MENU_KEY_HOLD:
        if (step != CHOOSE)
            save();
        on = false;
        break;
    case MENU_KEY_BACK:
        if (step == CHOOSE) {
            on = false;
        } else {
            memcpy(places(), before, sizeof(before));
            *row() = row_before;
            save();
            step = CHOOSE;
        }
        break;
    }
}

void osd_move_create_lines(lv_obj_t *parent, bool fhd) {
    for (int i = 0; i < 2; i++) {
        line[fhd][i] = lv_obj_create(parent);
        lv_obj_remove_style_all(line[fhd][i]);
        lv_obj_set_style_bg_opa(line[fhd][i], LV_OPA_COVER, 0);
        lv_obj_add_flag(line[fhd][i], LV_OBJ_FLAG_HIDDEN);
    }
}

void osd_move_create_arrows(lv_obj_t *parent, bool fhd) {
    for (int i = 0; i < 4; i++) {
        arrow[fhd][i] = lv_img_create(parent);
        lv_obj_add_flag(arrow[fhd][i], LV_OBJ_FLAG_HIDDEN);
    }
}

// left, right, up, down
static void draw_arrow(int which, int size, uint32_t color) {
    const float middle = (size - 1) / 2.f, half = size * .29f, edge = size / 12.f;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const float along = which == 0 ? middle - x : which == 1 ? x - middle
                                                      : which == 2   ? middle - y
                                                                     : y - middle;
            const float across = fabsf(which < 2 ? y - middle : x - middle);
            const float out = fmaxf(-half * .6f - along, (across + along * 1.f - half * .6f) * .75f);
            arrow_pixels[which][y * size + x] = out <= 0 ? 0xFF000000 | color : out <= edge ? 0xFF010101
                                                                                            : 0;
        }
    lv_img_dsc_t *p = &arrow_picture[which];
    p->header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    p->header.w = p->header.h = size;
    p->data = (const uint8_t *)arrow_pixels[which];
    p->data_size = size * size * 4;
}

static void show(lv_obj_t *obj, bool visible) {
    if (visible)
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static int scaled(int n, bool fhd) {
    return fhd ? n * 3 / 2 : n;
}

void osd_move_update(const osd_box_t *boxes, int n, bool fhd, int pad) {
    static uint32_t drawn_color;
    static bool drawn_fhd;
    static stop_t stops[MAX_STOPS + 1];
    osd_box_t b;

    if (on) {
        memcpy(box, boxes, n * sizeof(*box));
        count = n;
    }
    const bool moving = on && step != CHOOSE && chosen_box(&b);
    bool fits[4] = {false};
    int at = -1;
    if (moving) {
        const int found = find_stops(stops, &b), now = step == SIDEWAYS ? b.x : b.y;
        for (int i = 0; i < found && at < 0; i++)
            if (stops[i].at == now)
                at = stops[i].line;

        if (drawn_color != menu_hud_mark() || drawn_fhd != fhd) {
            drawn_color = menu_hud_mark(), drawn_fhd = fhd;
            for (int i = 0; i < 4; i++) {
                draw_arrow(i, scaled(ARROW, fhd), drawn_color);
                lv_img_set_src(arrow[fhd][i], &arrow_picture[i]);
            }
        }
        const int x[4] = {b.x - ARROW - 6, b.x + b.w + 6, b.x + (b.w - ARROW) / 2, b.x + (b.w - ARROW) / 2};
        const int y[4] = {b.y + (b.h - ARROW) / 2, b.y + (b.h - ARROW) / 2, b.y - ARROW, b.y + b.h};
        for (int i = 0; i < 4; i++) {
            fits[i] = x[i] >= 0 && y[i] >= 0 && x[i] + ARROW <= W && y[i] + ARROW <= H && (i < 2) == (step == SIDEWAYS);
            lv_obj_set_pos(arrow[fhd][i], scaled(x[i], fhd) - pad, scaled(y[i], fhd) - pad);
        }
    }
    for (int i = 0; i < 4; i++)
        show(arrow[fhd][i], fits[i]);

    const int length = scaled(step == SIDEWAYS ? H : W, fhd);
    if (moving && at >= 0) {
        lv_obj_set_style_bg_color(line[fhd][0], lv_color_hex(1), 0);
        lv_obj_set_style_bg_color(line[fhd][1], lv_color_hex(menu_hud_mark()), 0);
        for (int i = 0; i < 2; i++) {
            const int wide = scaled(i ? LINE : LINE + 4, fhd), place = scaled(at, fhd) - wide / 2;
            lv_obj_set_size(line[fhd][i], step == SIDEWAYS ? wide : length, step == SIDEWAYS ? length : wide);
            lv_obj_set_pos(line[fhd][i], (step == SIDEWAYS ? place : 0) - pad, (step == SIDEWAYS ? 0 : place) - pad);
        }
    }
    show(line[fhd][0], moving && at >= 0);
    show(line[fhd][1], moving && at >= 0);
}
