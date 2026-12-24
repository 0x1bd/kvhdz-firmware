#include "ui/ui_porting.h"
#include "ui/menu_view.h"

#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>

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

#ifdef HDZBOXPRO
static int keep_y1, keep_y2; // rows that LVGL must not draw
#ifdef EMULATOR_BUILD
static uint32_t ui_screen[DISP_HOR_RES_HD * DISP_VER_RES_HD];
#endif
#endif

static void hdz_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    static int orbit_flush = 0;

    if (menu_owns_screen()) {
        lv_disp_flush_ready(disp);
        return;
    }

    // Manipulates the orbiting speed
    if (++orbit_flush % 500 == 0) {
        disp_orbit_state |= ORBIT_FLUSH;
    }

#ifndef EMULATOR_BUILD
    for (lv_coord_t y = area->y1 + disp_orbit_y; y <= area->y2; y++) {
        fbdev.fb_mem_offset = (y * (disp_drv.hor_res - DISP_OVERSCAN) + disp_orbit_x) * 4;
        fbdev.fb_fix.smem_len = 4 * (area->x2 - area->x1 + 1 - DISP_OVERSCAN);
#ifdef HDZBOXPRO
        if (y < keep_y1 || y >= keep_y2)
#endif
            memcpy(fbdev.fb_mem + fbdev.fb_mem_offset, ((char *)color_p), fbdev.fb_fix.smem_len);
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
#ifdef HDZBOXPRO
    if (keep_y2 > keep_y1) {
        const SDL_Rect r = {0, keep_y1, DISP_HOR_RES_HD, keep_y2 - keep_y1};
        SDL_UpdateTexture(texture, &r, &ui_screen[keep_y1 * DISP_HOR_RES_HD], DISP_HOR_RES_HD * 4);
        SDL_RenderCopy(renderer, texture, &r, &r);
    }
#endif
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

#ifdef HDZBOXPRO
void ui_fill(uint32_t color, int y1, int y2) {
    uint32_t row[DISP_HOR_RES_HD];
    for (int x = 0; x < DISP_HOR_RES_HD; x++)
        row[x] = color;
    for (int y = y1; y < y2; y++)
        ui_flush_row(row, y);
    ui_flush_end(y1, y2);
}

void ui_keep_rows(int y1, int y2) {
    keep_y1 = y1, keep_y2 = y2;
    lv_obj_invalidate(lv_scr_act());
}

#ifndef EMULATOR_BUILD
void ui_flush(const uint32_t *buf, int x, int y, int w, int h) {
    for (int j = y; j < y + h; j++)
        memcpy((uint32_t *)fbdev.fb_mem + j * DISP_HOR_RES_HD + x, &buf[j * DISP_HOR_RES_HD + x], w * 4);
}

void ui_flush_row(const uint32_t *row, int y) {
    memcpy((uint32_t *)fbdev.fb_mem + y * DISP_HOR_RES_HD, row, DISP_HOR_RES_HD * 4);
}

void ui_flush_end(int y1, int y2) {
    void *area[2] = {(uint32_t *)fbdev.fb_mem + y1 * DISP_HOR_RES_HD, (uint32_t *)fbdev.fb_mem + y2 * DISP_HOR_RES_HD};
    ioctl(fbdev.fb, FBIO_CACHE_SYNC, area);
}
#else
void ui_flush(const uint32_t *buf, int x, int y, int w, int h) {
    for (int j = y; j < y + h; j++)
        memcpy(&ui_screen[j * DISP_HOR_RES_HD + x], &buf[j * DISP_HOR_RES_HD + x], w * 4);
}

void ui_flush_row(const uint32_t *row, int y) {
    memcpy(&ui_screen[y * DISP_HOR_RES_HD], row, DISP_HOR_RES_HD * 4);
}

void ui_flush_end(int y1, int y2) {
    if (keep_y2 > keep_y1) { // shown together with the next LVGL picture
        lv_obj_invalidate(lv_scr_act());
        return;
    }
    const SDL_Rect r = {0, 0, DISP_HOR_RES_HD, DISP_VER_RES_HD};
    SDL_LockMutex(global_sdl_mutex);
    SDL_UpdateTexture(texture, &r, ui_screen, DISP_HOR_RES_HD * 4);
    SDL_RenderCopy(renderer, texture, &r, &r);
    SDL_RenderPresent(renderer);
    SDL_UnlockMutex(global_sdl_mutex);
}
#endif
#endif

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
