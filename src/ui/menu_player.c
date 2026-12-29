#include "ui/menu_screen.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "core/video_files.h"
#include "player/media.h"
#include "record/record_definitions.h"
#include "ui/menu_draw.h"
#include "ui/menu_spring.h"
#include "ui/ui_porting.h"

#define TOP       552 // the controls are below, the video shows through above
#define LINE_Y    690
#define LINE_X    230
#define LINE_W    820
#define TICKS     82
#define SHOW_MS   3000
#define STEP_MS   5000
#define CUT_STEP  1000 // a video can only start at a full picture, there is one every second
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

typedef enum { PLAY,
               CUT_START,
               CUT_END } player_mode_t;
static player_mode_t mode;
static uint32_t cut_from, cut_to, cut_length;
static char file_name[300], cut_label[VIDEO_NAME_LEN];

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

static menu_result_t cut(void) {
    switch (video_file_cut(file_name, cut_from, cut_to, cut_length, cut_label, sizeof(cut_label))) {
    case VIDEO_CUT_OK:
        return (menu_result_t){"Saved", "The whole video is still there"};
    case VIDEO_CUT_FULL:
        return (menu_result_t){"SD card full", "Delete some videos first"};
    default:
        return (menu_result_t){"Not saved", "This part could not be saved"};
    }
}

static void show_cut(void) {
    if (cut_label[0])
        menu_show_video(cut_label);
    else
        menu_open_videos();
}

static void ask_cut(uint32_t end) {
    static char line[64];
    const menu_work_t work = {"Saving", line, cut, video_file_cut_percent, NULL, "Save this part?", line, show_cut};
    const unsigned from = cut_from / 1000, to = (end + 999) / 1000;
    cut_to = end, cut_length = length, cut_label[0] = 0;
    snprintf(line, sizeof(line), "%u:%02u to %u:%02u", from / 60, from % 60, to / 60, to % 60);
    draw_over_video(false);
    media_exit(media);
    media = NULL;
    menu_work(&work);
}

static float time_x(float ms) {
    return LINE_X + LINE_W * (length ? LV_CLAMP(0, ms / length, 1) : 0);
}

static void draw_line(float x, float top, float bottom, float w, uint32_t color) {
    draw_bar(x, top - 2, bottom + 2, w + 4, 0);
    draw_bar(x, top, bottom, w, color);
}

static void draw_time(int x, bool right, uint32_t ms) {
    char text[16];
    snprintf(text, sizeof(text), "%u:%02u", (unsigned)(ms / 60000), (unsigned)(ms / 1000 % 60));
    draw_text_outlined(x, LINE_Y, 52, DRAW_WHITE, right, text);
}

static void draw_controls(uint32_t position) {
    const float x = time_x(s_time.p);
    draw_slot(0);
    if (!media) {
        draw_text_outlined(80, LINE_Y, 52, DRAW_WHITE, false, "This video cannot be played");
        return;
    }
    for (int i = 0; i <= TICKS; i++) {
        const float tick = LINE_X + (float)LINE_W * i / TICKS, d = fminf(1, fabsf(tick - x) / 60);
        const bool lit = tick <= x && (mode == PLAY || (mode == CUT_END && tick >= time_x(cut_from)));
        draw_line(tick, LINE_Y - 14 - 22 * (1 - d * d) * (1 - d * d), LINE_Y, 4, lit ? DRAW_LIGHT : DRAW_TICK);
    }
    if (mode == CUT_END)
        draw_line(time_x(cut_from), LINE_Y - 72, LINE_Y + 12, 12, DRAW_WHITE);
    if (mode != PLAY)
        draw_text_outlined(80, LINE_Y - 90, 52, DRAW_WHITE, false, mode == CUT_START ? "Press where it starts" : "Press where it ends");
    for (int i = 0; i < star_count; i++)
        draw_line(time_x(stars[i]), LINE_Y - 52, LINE_Y, 6, DRAW_WHITE);
    draw_line(x, LINE_Y - 72, LINE_Y + 12, 12, DRAW_RED);
    draw_time(80, false, position);
    draw_time(1240, true, length);
    if (!playing)
        draw_text_outlined(1240, LINE_Y - 56, 40, DRAW_WHITE, true, "Paused");
}

static bool frame(float dt, bool repaint) {
    static uint32_t last_position;
    static bool last_playing;
    static player_mode_t last_mode;

    if (finished && !seeking) {
        if (mode == CUT_END && length > cut_from + CUT_STEP)
            ask_cut(length);
        else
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

    const bool show = !media || mode != PLAY || seeking || lv_tick_elaps(shown_at) < SHOW_MS;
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
    if (go || all || position / 1000 != last_position / 1000 || playing != last_playing || mode != last_mode) {
        draw_controls(position);
        draw_commit(all, TOP, DRAW_HEIGHT);
    }
    visible = true;
    last_position = position, last_playing = playing, last_mode = mode;
    return go;
}

static void key(menu_key_t key) {
    shown_at = lv_tick_get();
    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV: {
        if (!length)
            break;
        const uint32_t from = seeking ? wanted : now, step = mode == PLAY ? STEP_MS : CUT_STEP;
        if (key == MENU_KEY_NEXT)
            wanted = LV_MIN(from + step, length > 1000 ? length - 1000 : 0);
        else
            wanted = from > step ? from - step : 0;
        wanted_at = shown_at;
        seeking = true;
        break;
    }
    case MENU_KEY_PRESS:
        if (!media) {
            quit();
            break;
        }
        if (mode != PLAY) {
            const uint32_t position = seeking ? wanted : now;
            if (!length)
                break;
            if (mode == CUT_END && position >= cut_from + CUT_STEP) {
                ask_cut(position);
                break;
            }
            cut_from = position; // again if it's before the start
            mode = CUT_END;
            break;
        }
        playing = !playing;
        control(playing ? PLAYER_START : PLAYER_PAUSE, 0);
        break;
    case MENU_KEY_BACK:
    case MENU_KEY_HOLD:
        if (mode == CUT_END) {
            mode = CUT_START;
            break;
        }
        quit();
        break;
    }
}

static void open_player(const char *file, player_mode_t m) {
    static const menu_screen_t screen = {frame, key};

    mode = m;
    snprintf(file_name, sizeof(file_name), "%s", file);
    load_stars(file_name);
    now = length = 0;
    finished = seeking = visible = false;
    playing = true;
    spring_snap(&s_time, 0);
    shown_at = lv_tick_get();
    media = media_instantiate(file_name, notify);
    control(PLAYER_START, 0);
    draw_over_video(true);
    menu_open_screen(&screen);
}

void menu_play(const char *file) {
    open_player(file, PLAY);
}

void menu_cut(const char *file) {
    open_player(file, CUT_START);
}
