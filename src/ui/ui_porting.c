#include "ui/ui_porting.h"
#include "ui/menu_view.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <log/log.h>

#include "../core/common.hh"
#include "../core/settings.h"
#include "fbtools.h"
#include "lvgl/lvgl.h"

#ifdef EMULATOR_BUILD
#include "SDLaccess.h"
static void *fb1, *fb2;
SDL_Window *window = NULL;
SDL_Renderer *renderer = NULL;
SDL_Texture *texture = NULL;
#ifndef WINDOW_NAME
#define WINDOW_NAME "HDZero"
#endif
#endif

typedef enum {
    ORBIT_NONE = 0x00,
    ORBIT_D = 0x01,
    ORBIT_R = 0x02,
    ORBIT_U = 0x04,
    ORBIT_L = 0x08,
    ORBIT_FLUSH = 0x10,
} orbit_state_t;

FBDEV fbdev;
static lv_disp_draw_buf_t draw_buf;
static lv_color_t disp_buf[DRAW_HOR_RES_FHD * DRAW_VER_RES_FHD * 4];
static lv_disp_drv_t disp_drv;
static orbit_state_t disp_orbit_state = ORBIT_NONE;
static int disp_orbit_x, disp_orbit_y;
static lv_disp_t *disp;

#define BUFFERS      3
#define BUFFER_BYTES (DISP_HOR_RES_FHD * DISP_VER_RES_FHD * 4)
#define TILE_W       32
#define TILE_H       24

static uint8_t stale[BUFFERS][DISP_VER_RES_HD / TILE_H][DISP_HOR_RES_HD / TILE_W]; // not copied to this buffer yet

static struct {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    bool on;
    int buffers;
    int shown, queued, next; // queued and next are -1 without one, next is on its way to the screen
} flip = {.mutex = PTHREAD_MUTEX_INITIALIZER, .changed = PTHREAD_COND_INITIALIZER, .queued = -1, .next = -1, .buffers = 1};

static int keep_y1, keep_y2; // rows that LVGL must not draw
#ifdef EMULATOR_BUILD
static uint32_t ui_screen[BUFFERS][DISP_HOR_RES_FHD * DISP_VER_RES_FHD];
#endif

bool ui_is_scaled(void) {
    return DISP_HOR_RES_FHD > DISP_HOR_RES_HD && disp_drv.hor_res == DRAW_HOR_RES_FHD;
}

static int scaled(int n) {
    return ui_is_scaled() ? n + n / 2 : n;
}

static int screen_w(void) {
    return scaled(DISP_HOR_RES_HD);
}

static void hdz_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    static int orbit_flush = 0;

    if (menu_owns_screen()) {
        lv_disp_flush_ready(disp);
        return;
    }
    ui_flip_finish();
    flip.shown = 0;

    // Manipulates the orbiting speed
    if (++orbit_flush % 500 == 0) {
        disp_orbit_state |= ORBIT_FLUSH;
    }

#ifndef EMULATOR_BUILD
    for (lv_coord_t y = area->y1 + disp_orbit_y; y <= area->y2; y++) {
        fbdev.fb_mem_offset = (y * (disp_drv.hor_res - DISP_OVERSCAN) + disp_orbit_x) * 4;
        if (y < scaled(keep_y1) || y >= scaled(keep_y2))
            memcpy(fbdev.fb_mem + fbdev.fb_mem_offset, ((char *)color_p), 4 * (area->x2 - area->x1 + 1 - DISP_OVERSCAN));
        color_p += (area->x2 - area->x1 + 1);
    }

    fb_sync(&fbdev);
#else
    SDL_LockMutex(global_sdl_mutex);
    SDL_Rect
        src = {
            .x = 0,
            .y = 0,
            .w = disp_drv.hor_res,
            .h = disp_drv.ver_res,
        },
        dst = {
            .x = 0,
            .y = 0,
            .w = disp_drv.hor_res - DISP_OVERSCAN,
            .h = disp_drv.ver_res - DISP_OVERSCAN,
        };

    SDL_UpdateTexture(texture, &src, color_p, disp_drv.hor_res * ((LV_COLOR_DEPTH + 7) / 8));
    src.x = disp_orbit_x;
    src.w = dst.w;
    src.y = disp_orbit_y;
    src.h = dst.h;
    SDL_RenderCopy(renderer, texture, &src, &dst);
    if (keep_y2 > keep_y1) {
        const SDL_Rect r = {0, scaled(keep_y1), screen_w(), scaled(keep_y2) - scaled(keep_y1)};
        SDL_UpdateTexture(texture, &r, &ui_screen[0][r.y * r.w], r.w * 4);
        SDL_RenderCopy(renderer, texture, &r, &r);
    }
    SDL_RenderPresent(renderer);
    SDL_UnlockMutex(global_sdl_mutex);
#endif

    if (disp_orbit_state & ORBIT_FLUSH) {
        disp_orbit_state &= ~ORBIT_FLUSH;

        int pixels = 1 << g_setting.osd.orbit;

        if (disp_orbit_state & ORBIT_D && disp_orbit_y < pixels) {
            disp_orbit_y += 1;
            if (disp_orbit_y == pixels) {
                disp_orbit_state &= ~ORBIT_D;
                disp_orbit_state |= ORBIT_R;
            }
        } else if (disp_orbit_state & ORBIT_R && disp_orbit_x < pixels) {
            disp_orbit_x += 1;
            if (disp_orbit_x == pixels) {
                disp_orbit_state &= ~ORBIT_R;
                disp_orbit_state |= ORBIT_U;
            }
        } else if (disp_orbit_state & ORBIT_U && disp_orbit_y > 0) {
            disp_orbit_y -= 1;
            if (disp_orbit_y == 0) {
                disp_orbit_state &= !ORBIT_U;
                disp_orbit_state |= ORBIT_L;
            }
        } else if (disp_orbit_state & ORBIT_L && disp_orbit_x > 0) {
            disp_orbit_x -= 1;
            if (disp_orbit_x == 0) {
                disp_orbit_state &= ~ORBIT_L;
                disp_orbit_state |= ORBIT_D;
            }
        }
    }

    lv_disp_flush_ready(disp);
}

#ifdef EMULATOR_BUILD
static void show_screen(void) {
    const SDL_Rect r = {0, 0, screen_w(), scaled(DISP_VER_RES_HD)};
    SDL_LockMutex(global_sdl_mutex);
    SDL_UpdateTexture(texture, &r, ui_screen[flip.shown], r.w * 4);
    SDL_RenderCopy(renderer, texture, &r, &r);
    SDL_RenderPresent(renderer);
    SDL_UnlockMutex(global_sdl_mutex);
}
#endif

static uint32_t *buffer_at(int index) {
#ifdef EMULATOR_BUILD
    return ui_screen[index];
#else
    return (uint32_t *)fbdev.fb_mem + index * (BUFFER_BYTES / 4);
#endif
}

static bool can_flip(void) {
    return flip.on && menu_owns_screen();
}

static void sync_rows(int index, int y1, int y2) {
#ifndef EMULATOR_BUILD
    uint32_t *buffer = buffer_at(index);
    void *area[2] = {buffer + scaled(y1) * screen_w(), buffer + scaled(y2) * screen_w()};
    ioctl(fbdev.fb, FBIO_CACHE_SYNC, area);
#endif
}

#ifndef EMULATOR_BUILD
static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void *flip_thread(void *arg) {
    struct fb_var_screeninfo var = fbdev.fb_var;
    const int rows = BUFFER_BYTES / fbdev.fb_fix.line_length;

    pthread_mutex_lock(&flip.mutex);
    for (;;) {
        while (flip.queued < 0)
            pthread_cond_wait(&flip.changed, &flip.mutex);
        flip.next = flip.queued;
        flip.queued = -1;
        pthread_cond_broadcast(&flip.changed);
        pthread_mutex_unlock(&flip.mutex);

        // the driver swaps at the next refresh and returns after it
        const double start = now_ms();
        var.yoffset = flip.next * rows;
        ioctl(fbdev.fb, FBIOPAN_DISPLAY, &var);
        if (now_ms() - start < .1)
            usleep(UI_REFRESH_MS * 1000);

        pthread_mutex_lock(&flip.mutex);
        flip.shown = flip.next;
        flip.next = -1;
        pthread_cond_broadcast(&flip.changed);
    }
    return NULL;
}
#endif

void ui_flip_start(void) {
#ifndef EMULATOR_BUILD
    const uint32_t line = fbdev.fb_fix.line_length;
    pthread_t thread;
    fbdev.fb_var.yoffset = 0;
    if (line && BUFFER_BYTES % line == 0 && fbdev.fb_var.xres >= DISP_HOR_RES_FHD && fbdev.fb_var.yres >= DISP_VER_RES_FHD)
        while (flip.buffers < BUFFERS && flip.buffers * BUFFER_BYTES / line + fbdev.fb_var.yres <= fbdev.fb_var.yres_virtual &&
               (flip.buffers + 1) * BUFFER_BYTES <= fbdev.fb_fix.smem_len)
            flip.buffers++;
    LOGI("%d screen buffers, %dx%d, %d rows", flip.buffers, fbdev.fb_var.xres, fbdev.fb_var.yres, fbdev.fb_var.yres_virtual);
    if (flip.buffers < 2 || ioctl(fbdev.fb, FBIOPAN_DISPLAY, &fbdev.fb_var))
        return;
    if (pthread_create(&thread, NULL, flip_thread, NULL))
        return;
#else
    flip.buffers = BUFFERS;
#endif
    for (int i = 1; i < flip.buffers; i++) {
        memcpy(buffer_at(i), buffer_at(0), BUFFER_BYTES);
        sync_rows(i, 0, DISP_VER_RES_HD);
    }
    flip.on = true;
}

static void flip_wait(bool all) {
    pthread_mutex_lock(&flip.mutex);
#ifdef EMULATOR_BUILD
    if (flip.queued >= 0) {
        flip.shown = flip.queued;
        flip.queued = -1;
        show_screen();
    }
#else
    while (flip.queued >= 0 || (all && flip.next >= 0))
        pthread_cond_wait(&flip.changed, &flip.mutex);
#endif
    pthread_mutex_unlock(&flip.mutex);
}

void ui_flip_finish(void) {
    flip_wait(true);
}

bool ui_flip_pace(void) {
#ifdef EMULATOR_BUILD
    flip_wait(true);
    return false;
#else
    pthread_mutex_lock(&flip.mutex);
    const bool full = flip.queued >= 0, busy = full || flip.next >= 0;
    pthread_mutex_unlock(&flip.mutex);
    if (full)
        flip_wait(false);
    else if (busy)
        usleep(300); // late, but the keys need the lock too
    return busy;
#endif
}

static int target(void) {
    static int last = 0;
    if (!can_flip())
        return 0;
    flip_wait(flip.buffers == 2);
    pthread_mutex_lock(&flip.mutex);
    if (last == flip.shown || last == flip.next)
        do
            last = (last + 1) % flip.buffers;
        while (last == flip.shown || last == flip.next);
    pthread_mutex_unlock(&flip.mutex);
    return last;
}

void ui_fill(uint32_t color, int y1, int y2) {
    ui_flip_finish();
    for (int i = 0; i < (flip.on ? flip.buffers : 1); i++) {
        uint32_t *p = buffer_at(i);
        for (int k = scaled(y1) * screen_w(); k < scaled(y2) * screen_w(); k++)
            p[k] = color;
        sync_rows(i, y1, y2);
        memset(stale[i][y1 / TILE_H], 0, (y2 - y1) / TILE_H * sizeof(stale[i][0]));
    }
#ifdef EMULATOR_BUILD
    show_screen();
#endif
}

void ui_screen_clear(void) {
    if (DISP_HOR_RES_FHD > DISP_HOR_RES_HD)
        ui_fill(0xFF000000, 0, DISP_VER_RES_HD);
}

void ui_keep_rows(int y1, int y2) {
    keep_y1 = y1, keep_y2 = y2;
    lv_obj_invalidate(lv_scr_act());
}

static void finish_frame(int index) {
    if (can_flip()) {
        pthread_mutex_lock(&flip.mutex);
        flip.queued = index;
        pthread_cond_broadcast(&flip.changed);
        pthread_mutex_unlock(&flip.mutex);
        return;
    }
#ifdef EMULATOR_BUILD
    if (keep_y2 > keep_y1) // shown together with the next LVGL picture
        lv_obj_invalidate(lv_scr_act());
    else
        show_screen();
#endif
}

static inline uint32_t average(uint32_t a, uint32_t b) {
    return (a & b) + (((a ^ b) & 0xFEFEFEFE) >> 1);
}

static void scale_row(uint32_t *restrict to, const uint32_t *restrict from, int w) {
    const int pairs = w / 2;
    for (int i = 0; i < pairs; i++) {
        const uint32_t a = from[i * 2], b = from[i * 2 + 1];
        to[i * 3] = a;
        to[i * 3 + 1] = average(a, b);
        to[i * 3 + 2] = b;
    }
    if (w & 1)
        to[pairs * 3] = from[w - 1];
}

void ui_scale(uint32_t *to, int to_stride, const uint32_t *from, int from_stride, int w, int h) {
    uint32_t first[DISP_HOR_RES_HD * 3 / 2], middle[DISP_HOR_RES_HD * 3 / 2], second[DISP_HOR_RES_HD * 3 / 2];
    const int out = w + w / 2;
    for (int y = 0; y < h; y += 2, to += 3 * to_stride, from += 2 * from_stride) {
        scale_row(first, from, w);
        memcpy(to, first, out * 4);
        if (y + 1 == h)
            break;
        scale_row(second, from + from_stride, w);
        for (int i = 0; i < out; i++)
            middle[i] = average(first[i], second[i]);
        memcpy(to + to_stride, middle, out * 4);
        memcpy(to + 2 * to_stride, second, out * 4);
    }
}

void ui_changed(int x, int y, int w, int h) {
    for (int i = 0; i < BUFFERS; i++)
        for (int j = y / TILE_H; j < (y + h) / TILE_H; j++)
            memset(&stale[i][j][x / TILE_W], 1, w / TILE_W);
}

void ui_flush(const uint32_t *buf, int y1, int y2) {
    const int index = target();
    uint32_t *to = buffer_at(index);
    int first = DISP_VER_RES_HD, last = 0;

    for (int j = y1 / TILE_H; j < y2 / TILE_H; j++) {
        uint8_t *tiles = stale[index][j];
        for (int i = 0; i < DISP_HOR_RES_HD / TILE_W; i++) {
            if (!tiles[i])
                continue;
            int end = i;
            while (end < DISP_HOR_RES_HD / TILE_W && tiles[end])
                tiles[end++] = 0;
            const uint32_t *from = &buf[j * TILE_H * DISP_HOR_RES_HD + i * TILE_W];
            uint32_t *at = &to[scaled(j * TILE_H) * screen_w() + scaled(i * TILE_W)];
            const int w = (end - i) * TILE_W;
            if (ui_is_scaled())
                ui_scale(at, DISP_HOR_RES_FHD, from, DISP_HOR_RES_HD, w, TILE_H);
            else
                for (int y = 0; y < TILE_H; y++)
                    memcpy(&at[y * DISP_HOR_RES_HD], &from[y * DISP_HOR_RES_HD], w * 4);
            i = end;
            first = LV_MIN(first, j * TILE_H), last = (j + 1) * TILE_H;
        }
    }
    if (last) {
        sync_rows(index, first, last); // takes milliseconds, only once per frame
        finish_frame(index);
    }
}

void ui_flush_row(const uint32_t *row, int y) {
    static uint32_t pair[2][DISP_HOR_RES_HD]; // scaled two rows at a time
    if (!ui_is_scaled()) {
        memcpy(buffer_at(target()) + y * DISP_HOR_RES_HD, row, DISP_HOR_RES_HD * 4);
        return;
    }
    memcpy(pair[y & 1], row, sizeof(pair[0]));
    if (y & 1)
        ui_scale(buffer_at(target()) + scaled(y - 1) * DISP_HOR_RES_FHD, DISP_HOR_RES_FHD, pair[0], DISP_HOR_RES_HD, DISP_HOR_RES_HD, 2);
}

void ui_flush_rows_end(void) {
    const int index = target();
    sync_rows(index, 0, DISP_VER_RES_HD);
    finish_frame(index);
}

int lvgl_init_porting() {
#ifndef EMULATOR_BUILD
    memset(&fbdev, 0x0, sizeof(FBDEV));
    strncpy(fbdev.dev, "/dev/fb0", sizeof(fbdev.dev));
    if (fb_open(&fbdev) == -1) {
        LOGE("open frame buffer error");
        return -1;
    }
    LOGI("register disp drv");

    lv_disp_draw_buf_init(&draw_buf, disp_buf, NULL, DRAW_HOR_RES_FHD * DRAW_VER_RES_FHD * 4);

    lv_disp_drv_init(&disp_drv);
#else
    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) {
        SDL_InitSubSystem(SDL_INIT_VIDEO);
    } else {
        LOGI("SDL already initialised.");
    }

    SDL_LockMutex(global_sdl_mutex);
    window = SDL_CreateWindow(WINDOW_NAME,
                              SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                              DISP_HOR_RES_FHD, DISP_VER_RES_FHD, 0);

    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);

    texture = SDL_CreateTexture(renderer,
                                (LV_COLOR_DEPTH == 32) ? (SDL_PIXELFORMAT_ARGB8888) : (SDL_PIXELFORMAT_RGB565),
                                SDL_TEXTUREACCESS_STREAMING,
                                DRAW_HOR_RES_FHD,
                                DRAW_VER_RES_FHD);
    SDL_UnlockMutex(global_sdl_mutex);

    fb1 = malloc(DRAW_HOR_RES_FHD * DRAW_VER_RES_FHD * ((LV_COLOR_DEPTH + 7) / 8));
    fb2 = malloc(DRAW_HOR_RES_FHD * DRAW_VER_RES_FHD * ((LV_COLOR_DEPTH + 7) / 8));

    lv_disp_draw_buf_init(&draw_buf, fb1, fb2, DRAW_HOR_RES_FHD * DRAW_VER_RES_FHD);
    lv_disp_drv_init(&disp_drv);
#endif

    disp_drv.full_refresh = 1;
    disp_drv.flush_cb = hdz_disp_flush;
    disp_drv.draw_buf = &draw_buf;
    disp_drv.hor_res = DRAW_HOR_RES_FHD;
    disp_drv.ver_res = DRAW_VER_RES_FHD;
    disp = lv_disp_drv_register(&disp_drv);

    return 0;
}

int lvgl_switch_to_720p() {
    lvgl_screen_orbit(false);
    lv_disp_draw_buf_init(&draw_buf, disp_buf, NULL, DRAW_HOR_RES_HD * DRAW_VER_RES_HD * 4);
    disp_drv.draw_buf = &draw_buf;
    disp_drv.hor_res = DRAW_HOR_RES_HD;
    disp_drv.ver_res = DRAW_VER_RES_HD;
    lv_disp_drv_update(disp, &disp_drv);
    lvgl_screen_orbit(g_setting.osd.orbit > 0);
    return 0;
}

int lvgl_switch_to_1080p() {
    lvgl_screen_orbit(false);
    lv_disp_draw_buf_init(&draw_buf, disp_buf, NULL, DRAW_HOR_RES_FHD * DRAW_VER_RES_FHD * 4);
    disp_drv.draw_buf = &draw_buf;
    disp_drv.hor_res = DRAW_HOR_RES_FHD;
    disp_drv.ver_res = DRAW_VER_RES_FHD;
    lv_disp_drv_update(disp, &disp_drv);
    lvgl_screen_orbit(g_setting.osd.orbit > 0);
    return 0;
}

void lvgl_screen_orbit(bool enable) {
    if (enable) {
        disp_orbit_state = ORBIT_D;
    } else {
        disp_orbit_state = ORBIT_NONE;
        disp_orbit_x = 0;
        disp_orbit_y = 0;
    }
}
