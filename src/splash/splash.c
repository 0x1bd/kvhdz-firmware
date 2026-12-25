// The start screen. Runs on its own while the main application is still loading.
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "core/defines.h"
#include "driver/fbtools.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/screen.h"
#include "logo.h"
#include "splash.h"
#include "util/filesystem.h"
#include "util/system.h"

#define WIDTH  1280
#define HEIGHT 720
#define BAR_X  520
#define BAR_Y  560
#define BAR_W  240
#define BAR_H  4

#define TIME_FILE "/mnt/app/boot_time" // how long the last start took, in ms
#define TIME_MAX  30000

static FBDEV fb = {.dev = "/dev/fb0"};
static volatile sig_atomic_t stop;

static void on_stop(int sig) {
    stop = 1;
}

static int now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void draw_logo(uint32_t *screen) {
    const int size = LOGO_W * LOGO_H;
    const int left = (WIDTH - LOGO_W) / 2;
    const int top = 340 - LOGO_H / 2;
    int at = 0;
    for (unsigned i = 0; i + 1 < sizeof(logo_runs); i += 2) {
        const int alpha = logo_runs[i] & 127;
        const uint32_t color = logo_runs[i] & 128 ? 0xE50012 : 0xD9D9D9;
        uint32_t c = 0xFF000000;
        for (int shift = 0; shift < 24; shift += 8)
            c |= (((color >> shift) & 255) * alpha / 127) << shift;
        for (int n = logo_runs[i + 1]; n && at < size; n--, at++)
            screen[(top + at / LOGO_W) * WIDTH + left + at % LOGO_W] = c;
    }
}

static void draw_bar(uint32_t *screen, int filled) {
    for (int y = BAR_Y; y < BAR_Y + BAR_H; y++)
        for (int x = 0; x < BAR_W; x++)
            screen[y * WIDTH + BAR_X + x] = x < filled ? 0xFFE50012 : 0xFF303030;
    void *area[2] = {screen + BAR_Y * WIDTH, screen + (BAR_Y + BAR_H) * WIDTH};
    ioctl(fb.fb, FBIO_CACHE_SYNC, area);
}

static int last_time(void) {
    int ms = 0;
    FILE *f = fopen(TIME_FILE, "r");
    if (f) {
        if (fscanf(f, "%d", &ms) != 1)
            ms = 0;
        fclose(f);
    }
    return ms > 500 && ms < TIME_MAX ? ms : 5000;
}

static void set_clock_phase(void) {
    unsigned phase = 0;
    char line[128];
    FILE *f = fopen("/etc/pclk_phase.cfg", "r");
    if (f) {
        while (fgets(line, sizeof(line), f))
            if (sscanf(line, "VIDEO_SOURCE_MENU_UI %x", &phase) == 1)
                break;
        fclose(f);
    }
    snprintf(line, sizeof(line), "aww 0x06542008 0x%08x", 3 | ((phase >> 2) & 1) << 3);
    system_exec(line);
}

// has to match Display_UI_init(), which skips these steps afterwards
static void screen_on(void) {
    I2C_Write(ADDR_FPGA, 0x8C, 0x00);
    I2C_Write(ADDR_FPGA, 0x8A, 0x00);
    I2C_Write(ADDR_FPGA, 0x8d, 0x14);
    I2C_Write(ADDR_FPGA, 0x8e, 0x84);
    I2C_Write(ADDR_FPGA, 0x80, 0x00);
    I2C_Write(ADDR_FPGA, 0x84, 0x11);
    system_exec("dispw -s vdpo 720p90");
    I2C_Write(ADDR_FPGA, 0x20, 0x00);
    I2C_Write(ADDR_FPGA, 0x06, 0x0F);
    set_clock_phase();
    screen.display(1);
    system_exec("aww 0x06542018 0x00000044");
}

int main(void) {
    const int start = now_ms();
    signal(SIGTERM, on_stop);
    fs_printf(SPLASH_PID_FILE, "%d", getpid());

    // some pins are only set up by the main application, this one can restart the video chip
    gpio_open(GPIO_FPGA_RESET);
    gpio_set(GPIO_FPGA_RESET, 0);
    iic_init();
    screen.display(0);

    system_exec("dispw -x"); // loads the display driver, there is no fb0 before
    // the memory is made for 1920x1080, but only 1280x720 of it is shown, without gaps between the rows
    if (fb_open(&fb) || fb.fb_fix.smem_len < WIDTH * HEIGHT * 4 || fb.fb_var.bits_per_pixel != 32) {
        fs_printf("/tmp/splash.err", "no screen: %u bytes, %u bit\n", fb.fb_fix.smem_len, fb.fb_var.bits_per_pixel);
        unlink(SPLASH_PID_FILE);
        return 1;
    }
    uint32_t *pixels = fb.fb_mem;
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        pixels[i] = 0xFF000000;
    draw_logo(pixels);
    draw_bar(pixels, 0);
    fb_sync(&fb);
    screen_on();

    const int last = last_time();
    const int on = now_ms();
    const float wait = last - (on - start) > 500 ? last - (on - start) : 500;
    int filled = 0;
    while (!stop && now_ms() - start < TIME_MAX) {
        // slows down at the end if this start takes longer than the last one
        const float t = (now_ms() - on) / wait;
        const int next = BAR_W * (t < .9f ? t : 1 - .1f * expf((.9f - t) / .1f));
        if (next != filled)
            draw_bar(pixels, filled = next);
        usleep(8000);
    }

    draw_bar(pixels, BAR_W);
    const int end = now_ms();
    if (stop && abs(end - start - last) > 300)
        fs_printf(TIME_FILE, "%d", end - start);
    fs_printf("/tmp/splash.log", "start %d\nscreen on %d\nmenu ready %d\nexpected %d\n", start, on, end, last);
    fs_printf(SPLASH_DONE_FILE, "1");
    return 0;
}
