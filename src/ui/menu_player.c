#include "ui/menu_screen.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "player/media.h"
#include "record/record_definitions.h"
#include "ui/menu_draw.h"
#include "ui/menu_spring.h"
#include "ui/ui_porting.h"

#define TOP       576 // the controls are below, the video shows through above
#define LINE_Y    690
#define LINE_X    230
#define LINE_W    820
#define TICKS     82
#define SHOW_MS   3000
#define STEP_MS   5000
#define SEEK_WAIT 150
#define MAX_STARS 10
#define FINISHED  0xFFFFFFFE
#define NOT_READY 0xFFFFFFFF

static media_t *media;
static atomic_uint now, length;
static atomic_bool finished;
static bool playing, visible;
static uint32_t shown_at, wanted, wanted_at;
static bool seeking;
static spring_t s_time;
static int stars[MAX_STARS], star_count;

// called from the media thread
static void notify(media_info_t *info) {
    if (info->playing_time == FINISHED) {
        finished = true;
    } else if (info->playing_time != NOT_READY) {
        length = info->duration;
        now = info->playing_time;
    }
}

static void control(player_opt_t opt, uint32_t params) {
    player_cmd_t cmd = {opt, params};
    if (media)
        media_control(media, &cmd);
}

static void load_stars(const char *file) {
    char name[300];
    unsigned min, sec;
    star_count = 0;
    snprintf(name, sizeof(name), "%s" REC_starSUFFIX, file);
    FILE *f = fopen(name, "r");
    if (!f)
        return;
    while (star_count < MAX_STARS && fscanf(f, REC_starFORMAT, &min, &sec) == 2)
        stars[star_count++] = (min * 60 + sec) * 1000;
    fclose(f);
}

static void quit(void) {
    draw_over_video(false);
    if (media)
        media_exit(media);
    media = NULL;
    menu_open_videos();
}

static float time_x(float ms) {
    return LINE_X + LINE_W * (length ? LV_CLAMP(0, ms / length, 1) : 0);
}

static void draw_outlined(int x, int y, int size, bool right, const char *text) {
    for (int i = 0; i < 4; i++)
        draw_text(x + (i & 1 ? 2 : -2), y + (i & 2 ? 2 : -2), size, 0, right, 1, "%s", text);
    draw_text(x, y, size, DRAW_WHITE, right, 1, "%s", text);
}

static void draw_line(float x, float top, float bottom, float w, uint32_t color) {
    draw_bar(x, top - 2, bottom + 2, w + 4, 0);
    draw_bar(x, top, bottom, w, color);
}

static void draw_time(int x, bool right, uint32_t ms) {
    char text[16];
    snprintf(text, sizeof(text), "%u:%02u", (unsigned)(ms / 60000), (unsigned)(ms / 1000 % 60));
    draw_outlined(x, LINE_Y, 52, right, text);
}

static void draw_controls(uint32_t position) {
    const float x = time_x(s_time.p);
    draw_slot(0);
    if (!media) {
        draw_outlined(80, LINE_Y, 52, false, "This video cannot be played");
        return;
    }
    for (int i = 0; i <= TICKS; i++) {
        const float tick = LINE_X + (float)LINE_W * i / TICKS, d = fminf(1, fabsf(tick - x) / 60);
        draw_line(tick, LINE_Y - 14 - 22 * (1 - d * d) * (1 - d * d), LINE_Y, 4, tick <= x ? DRAW_LIGHT : DRAW_TICK);
    }
    for (int i = 0; i < star_count; i++)
        draw_line(time_x(stars[i]), LINE_Y - 52, LINE_Y, 6, DRAW_WHITE);
    draw_line(x, LINE_Y - 72, LINE_Y + 12, 12, DRAW_RED);
    draw_time(80, false, position);
    draw_time(1240, true, length);
    if (!playing)
        draw_outlined(1240, LINE_Y - 56, 40, true, "Paused");
}

static bool frame(float dt, bool repaint) {
    static uint32_t last_position;
    static bool last_playing;

    if (finished && !seeking) {
        quit();
        return true;
    }
    if (seeking && lv_tick_elaps(wanted_at) >= SEEK_WAIT) {
        control(PLAYER_PAUSE, 0);
        control(PLAYER_SEEK, wanted);
        if (playing)
            control(PLAYER_START, 0);
        now = wanted;
        finished = seeking = false;
    }
    if (repaint)
        ui_fill(0, 0, DRAW_HEIGHT);

    const bool show = !media || seeking || lv_tick_elaps(shown_at) < SHOW_MS;
    if (!show) {
        if (visible)
            ui_fill(0, TOP, DRAW_HEIGHT);
        visible = false;
        return false;
    }

    const uint32_t position = seeking ? wanted : now;
    if (!visible || !s_time.p)
        spring_snap(&s_time, position);
    spring_to(&s_time, position, 200, 28);
    const bool go = spring_step(&s_time, 20, dt);
    const bool all = repaint || !visible;
    if (go || all || position / 1000 != last_position / 1000 || playing != last_playing) {
        draw_controls(position);
        draw_commit(all, TOP, DRAW_HEIGHT);
    }
    visible = true;
    last_position = position, last_playing = playing;
    return go;
}

static void key(menu_key_t key) {
    shown_at = lv_tick_get();
    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV: {
        if (!length)
            break;
        const uint32_t from = seeking ? wanted : now;
        if (key == MENU_KEY_NEXT)
            wanted = LV_MIN(from + STEP_MS, length > 1000 ? length - 1000 : 0);
        else
            wanted = from > STEP_MS ? from - STEP_MS : 0;
        wanted_at = shown_at;
        seeking = true;
        break;
    }
    case MENU_KEY_PRESS:
        if (!media) {
            quit();
            break;
        }
        playing = !playing;
        control(playing ? PLAYER_START : PLAYER_PAUSE, 0);
        break;
    case MENU_KEY_BACK:
    case MENU_KEY_HOLD:
        quit();
        break;
    }
}

void menu_play(const char *file) {
    static const menu_screen_t screen = {frame, key};
    static char name[300];

    snprintf(name, sizeof(name), "%s", file);
    load_stars(name);
    now = length = 0;
    finished = seeking = visible = false;
    playing = true;
    spring_snap(&s_time, 0);
    shown_at = lv_tick_get();
    media = media_instantiate(name, notify);
    control(PLAYER_START, 0);
    draw_over_video(true);
    menu_open_screen(&screen);
}
