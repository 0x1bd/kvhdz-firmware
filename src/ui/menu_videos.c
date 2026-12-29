#include "ui/menu_screen.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lvgl/lvgl.h>
#include <lvgl/src/extra/libs/sjpg/tjpgd.h>

#include "core/common.hh"
#include "core/settings.h"
#include "core/video_files.h"
#include "ui/menu_draw.h"
#include "ui/menu_spring.h"

#define PIC_X     600
#define PIC_Y     180
#define PIC_W     640
#define PIC_H     360
#define ROW_H     74
#define BASE_Y    412
#define SETTLE_MS 120

typedef enum { LIST,
               ACTIONS,
               CONFIRM,
               PICK,
               PICKED,
               PICK_DONE } level_t;

static const char *const actions[] = {"Play", "Cut", "Mark", "Delete", "Select"}, *const answers[] = {"Keep", "Delete"};

static level_t level;
static int selected, choice;
static bool playing;
static bool picked[MAX_VIDEO_FILES];
static spring_t s_list, s_choice, s_light;
static uint32_t turned_at;

// The loader decodes into the picture that is not shown.
static uint32_t pictures[2][PIC_W * PIC_H];
static int shown_picture, serial;
static char shown_name[VIDEO_NAME_LEN], wanted_name[VIDEO_NAME_LEN];
static bool shown_ok, loading;

typedef struct {
    FILE *file;
    uint32_t *pixels;
    int w, h;
} jpeg_t;

static size_t jpeg_read(JDEC *jd, uint8_t *buf, size_t len) {
    jpeg_t *j = jd->device;
    return buf ? fread(buf, 1, len, j->file) : fseek(j->file, len, SEEK_CUR) ? 0
                                                                             : len;
}

static int jpeg_write(JDEC *jd, void *data, JRECT *r) {
    jpeg_t *j = jd->device;
    const uint8_t *p = data;
    for (int y = r->top; y <= r->bottom; y++)
        for (int x = r->left; x <= r->right; x++, p += 3)
            if (x < j->w && y < j->h)
                j->pixels[y * j->w + x] = 0xFF000000 | p[0] << 16 | p[1] << 8 | p[2];
    return 1;
}

static uint32_t between(uint32_t a, uint32_t b, int part) {
    const uint32_t rb = ((a & 0xFF00FF) * (256 - part) + (b & 0xFF00FF) * part) >> 8;
    const uint32_t g = ((a & 0x00FF00) * (256 - part) + (b & 0x00FF00) * part) >> 8;
    return 0xFF000000 | (rb & 0xFF00FF) | (g & 0x00FF00);
}

static void fit(const jpeg_t *j, uint32_t *out) {
    for (int y = 0; y < PIC_H; y++) {
        const int sy = y * (j->h - 1) * 256 / (PIC_H - 1), y1 = sy >> 8, y2 = LV_MIN(y1 + 1, j->h - 1);
        const uint32_t *top = &j->pixels[y1 * j->w], *bottom = &j->pixels[y2 * j->w];
        for (int x = 0; x < PIC_W; x++) {
            const int sx = x * (j->w - 1) * 256 / (PIC_W - 1), x1 = sx >> 8, x2 = LV_MIN(x1 + 1, j->w - 1);
            *out++ = between(between(top[x1], top[x2], sx & 255), between(bottom[x1], bottom[x2], sx & 255), sy & 255);
        }
    }
}

static bool load_jpeg(const char *name, uint32_t *out) {
    char pool[4096] __attribute__((aligned(8)));
    char path[300];
    JDEC jd;
    jpeg_t j = {0};
    bool ok = false;

    snprintf(path, sizeof(path), "%s%s." REC_packJPG, MEDIA_FILES_DIR, name);
    j.file = fopen(path, "rb");
    if (!j.file)
        return false;
    if (jd_prepare(&jd, jpeg_read, pool, sizeof(pool), &j) == JDR_OK && jd.width >= 16 && jd.height >= 16 && jd.width <= 1920 && jd.height <= 1088) {
        const int half = jd.width >= 2 * PIC_W;
        j.w = jd.width >> half, j.h = jd.height >> half;
        j.pixels = calloc(j.w * j.h, 4);
        if (j.pixels && jd_decomp(&jd, jpeg_write, half) == JDR_OK) {
            fit(&j, out);
            ok = true;
        }
        free(j.pixels);
    }
    fclose(j.file);
    return ok;
}

static void *loader(void *arg) {
    char name[VIDEO_NAME_LEN];
    pthread_mutex_lock(&lvgl_mutex);
    while (strcmp(shown_name, wanted_name)) {
        strcpy(name, wanted_name);
        uint32_t *out = pictures[!shown_picture];
        pthread_mutex_unlock(&lvgl_mutex);
        const bool ok = load_jpeg(name, out);
        pthread_mutex_lock(&lvgl_mutex);
        strcpy(shown_name, name);
        shown_ok = ok;
        if (ok)
            shown_picture = !shown_picture, serial++;
        spring_snap(&s_light, 0);
    }
    loading = false;
    pthread_mutex_unlock(&lvgl_mutex);
    return NULL;
}

static void load_picture(const media_file_node_t *video) {
    pthread_t thread;
    if (!strcmp(shown_name, video->label) || lv_tick_elaps(turned_at) < SETTLE_MS)
        return;
    strcpy(wanted_name, video->label);
    if (!loading && !pthread_create(&thread, NULL, loader, NULL)) {
        loading = true;
        pthread_detach(thread);
    }
}

static bool is_marked(const media_file_node_t *video) {
    return !strncmp(video->label, REC_hotPREFIX, strlen(REC_hotPREFIX));
}

static void video_name(const media_file_node_t *video, char *buf, int len) {
    char s[VIDEO_NAME_LEN], cut[24] = "";
    snprintf(s, sizeof(s), "%s", video->label + (is_marked(video) ? strlen(REC_hotPREFIX) : 0));
    char *suffix = strstr(s, VIDEO_CUT_SUFFIX);
    if (suffix) {
        const int nth = atoi(suffix + strlen(VIDEO_CUT_SUFFIX) + (suffix[strlen(VIDEO_CUT_SUFFIX)] == '_'));
        snprintf(cut, sizeof(cut), nth > 1 ? " cut %d" : " cut", nth);
        *suffix = 0;
    }
    int year, month, day, hour, min, sec, number, end = 0;

    if (sscanf(s, "%4d%2d%2d-%2d%2d%2d%n", &year, &month, &day, &hour, &min, &sec, &end) == 6 && !s[end])
        snprintf(buf, len, "%d.%d. %02d:%02d%s", day, month, hour, min, cut);
    else if (sscanf(s, REC_packPREFIX "%d%n", &number, &end) == 1 && !s[end])
        snprintf(buf, len, "Video %d%s", number, cut);
    else
        snprintf(buf, len, "%s%s", s, cut);
}

static int count_picked(int before, int *size) {
    int count = 0;
    for (int i = 0; i < before; i++)
        if (picked[i])
            count++, *size += video_file_get(i)->size;
    return count;
}

static int choice_count(void) {
    return level == ACTIONS ? ARRAY_SIZE(actions) : level == PICKED ? 3
                                                                    : 2;
}

static void draw_rows(const spring_t *position, int count, float alpha, void (*name)(int i, char *buf, int len)) {
    char text[64];
    const int first = (int)position->p - 4;
    for (int i = first; i < first + 10; i++) {
        const float d = i - position->p, away = fminf(1, fabsf(d));
        const float y = BASE_Y + d * ROW_H + (d > 0 ? away * 24 : -away * 22);
        if (i < 0 || i >= count || d <= -4 || d >= 4) {
            draw_text(0, 0, 40, 0, false, 0, "");
            continue;
        }
        name(i, text, sizeof(text));
        const uint32_t color = away < .5f ? DRAW_WHITE : level == PICK && picked[i] ? draw_accent
                                                                                    : DRAW_LIGHT;
        draw_text(80, y, draw_text_fit(text, 92 - away * 40, 490), color, false, alpha * LV_CLAMP(0, 2 * (4 - fabsf(d)), 1), "%s", text);
    }
}

static void name_of_video(int i, char *buf, int len) {
    video_name(video_file_get(i), buf, len);
}

static void name_of_choice(int i, char *buf, int len) {
    if (level == PICKED || level == PICK_DONE) {
        int size = 0;
        if (i == 1)
            snprintf(buf, len, "Delete %d", count_picked(get_videofile_cnt(), &size));
        else
            snprintf(buf, len, "%s", i ? "Cancel" : level == PICKED ? "Unselect"
                                                                    : "Keep");
        return;
    }
    const char *name = level == CONFIRM ? answers[i] : actions[i];
    snprintf(buf, len, "%s", level == ACTIONS && i == 2 && is_marked(video_file_get(selected)) ? "Marked" : name);
}

static bool frame(float dt, bool repaint) {
    const int count = get_videofile_cnt();

    spring_to(&s_list, selected, SPRING_TEXT);
    spring_to(&s_choice, choice, SPRING_TEXT);
    spring_to(&s_light, 1, 120, 24);
    bool go = spring_step(&s_list, .0005f, dt);
    go |= spring_step(&s_choice, .0005f, dt);
    go |= spring_step(&s_light, .01f, dt);

    draw_slot(0);
    draw_logo();
    draw_slab(36, 334);
    if (!count) {
        draw_text(80, BASE_Y, 92, DRAW_WHITE, false, 1, "No videos");
        draw_commit(repaint, 0, DRAW_HEIGHT);
        return false;
    }

    const media_file_node_t *video = video_file_get(selected);
    char name[VIDEO_NAME_LEN];
    load_picture(video);
    if (level == LIST || level == PICK)
        draw_rows(&s_list, count, 1, name_of_video);
    else
        draw_rows(&s_choice, choice_count(), 1, name_of_choice);

    draw_slot(16);
    if (shown_ok && !strcmp(shown_name, video->label))
        draw_image(pictures[shown_picture], serial, PIC_X, PIC_Y, PIC_W, PIC_H, s_light.p);
    else
        draw_box(PIC_X, PIC_Y, PIC_W, PIC_H, 0x1C1C1E);

    int size = 0;
    const int several = level >= PICK ? count_picked(count, &size) : 0;
    const bool asks_several = level == PICKED || level == PICK_DONE;
    video_name(video, name, sizeof(name));
    if (asks_several)
        snprintf(name, sizeof(name), several == 1 ? "%d video" : "%d videos", several);
    if (level != LIST && level != PICK)
        draw_text(PIC_X, PIC_Y - 28, draw_text_fit(name, 52, PIC_W), DRAW_WHITE, false, 1, "%s", name);
    draw_slot(18);
    draw_text(PIC_X, PIC_Y + PIC_H + 62, 52, DRAW_LIGHT, false, 1, "%d MB", asks_several ? size : video->size);
    if (level == PICK && picked[selected])
        draw_text(PIC_X + PIC_W, PIC_Y + PIC_H + 62, 52, draw_accent, true, 1, "Selected");
    else
        draw_text(PIC_X + PIC_W, PIC_Y + PIC_H + 62, 52, DRAW_LIGHT, true, !asks_several && (is_marked(video) || video->star), "%s", is_marked(video) ? "Marked" : "With marks");
    if (level == PICK)
        draw_text(1240, 72, 40, DRAW_LIGHT, true, 1, "%d selected", several);
    else
        draw_text(1240, 72, 40, DRAW_GRAY, true, 1, "%d of %d", selected + 1, count);
    draw_commit(repaint, 0, DRAW_HEIGHT);
    return go;
}

static void open_level(level_t l) {
    level = l;
    choice = 0;
    spring_snap(&s_choice, 0);
}

static void select_video(int i) {
    selected = LV_CLAMP(0, i, LV_MAX(0, get_videofile_cnt() - 1));
    turned_at = lv_tick_get();
}

static void select_by_label(const char *label) {
    select_video(0);
    for (int i = 0; i < get_videofile_cnt(); i++)
        if (!strcmp(video_file_get(i)->label, label))
            select_video(i);
    spring_snap(&s_list, selected);
}

static menu_result_t delete_picked(void) {
    return video_files_delete(picked) ? (menu_result_t){NULL} : (menu_result_t){"Not all deleted", "Please try again"};
}

static void show_rest(void) {
    int size = 0;
    const int place = selected - count_picked(selected, &size);
    menu_open_videos();
    select_video(place);
    spring_snap(&s_list, selected);
    turned_at -= SETTLE_MS;
}

static void start_delete(void) {
    static char line[32];
    const menu_work_t work = {"Deleting", line, delete_picked, video_files_delete_percent, NULL, NULL, NULL, show_rest};
    int size = 0;
    const int count = count_picked(get_videofile_cnt(), &size);
    snprintf(line, sizeof(line), count == 1 ? "%d video" : "%d videos", count);
    menu_work(&work);
}

static void press(void) {
    char path[300];

    if (!get_videofile_cnt()) {
        menu_open_screen(NULL);
        return;
    }
    if (level == LIST) {
        open_level(ACTIONS);
    } else if (level == PICK) {
        if (picked[selected])
            open_level(PICKED);
        else
            picked[selected] = true;
    } else if (level == PICKED || level == PICK_DONE) {
        if (choice == 1) {
            start_delete();
        } else if (choice == 0 && level == PICKED) {
            picked[selected] = false;
            open_level(PICK);
        } else {
            open_level(LIST);
        }
    } else if (level == CONFIRM) {
        if (choice) {
            video_file_delete(selected);
            select_video(selected);
            spring_snap(&s_list, selected);
        }
        open_level(LIST);
    } else if (choice <= 1) {
        snprintf(path, sizeof(path), "%s%s", MEDIA_FILES_DIR, video_file_get(selected)->filename);
        playing = true;
        (choice ? menu_cut : menu_play)(path);
    } else if (choice == 2) {
        snprintf(path, sizeof(path), REC_hotPREFIX "%s", video_file_get(selected)->label);
        if (video_file_mark(selected)) {
            select_by_label(path);
            open_level(LIST);
        }
    } else if (choice == 3) {
        open_level(CONFIRM);
    } else {
        memset(picked, 0, sizeof(picked));
        picked[selected] = true;
        open_level(PICK);
    }
}

static void key(menu_key_t key) {
    const int d = key == MENU_KEY_NEXT ? 1 : -1;
    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV:
        if (level == LIST || level == PICK)
            select_video(selected + d);
        else
            choice = LV_CLAMP(0, choice + d, choice_count() - 1);
        break;
    case MENU_KEY_PRESS:
        press();
        break;
    case MENU_KEY_BACK:
    case MENU_KEY_HOLD: {
        int size = 0;
        if (level == PICK)
            open_level(count_picked(get_videofile_cnt(), &size) ? PICK_DONE : LIST);
        else if (level == LIST || key == MENU_KEY_HOLD)
            menu_open_screen(NULL);
        else
            open_level(level == CONFIRM ? ACTIONS : level >= PICKED ? PICK
                                                                    : LIST);
        break;
    }
    }
}

static const menu_screen_t videos_screen = {frame, key};

void menu_show_video(const char *label) {
    menu_open_videos();
    select_by_label(label);
    turned_at -= SETTLE_MS;
}

void menu_open_videos(void) {
    static bool open_before = false;
    char name[VIDEO_NAME_LEN] = "";

    if (open_before && (playing || g_setting.menu.remember_place) && selected < get_videofile_cnt())
        strcpy(name, video_file_get(selected)->label);
    open_before = true;
    playing = false;

    walk_sdcard();
    select_by_label(name);
    open_level(LIST);
    turned_at -= SETTLE_MS;
    menu_open_screen(&videos_screen);
}
