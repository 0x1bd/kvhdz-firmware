// The start screen. Runs on its own while the main application is still loading.
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "core/defines.h"
#include "driver/fbtools.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/screen.h"
#include "font.h"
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

#define APP_LOG      "/tmp/start.log"
#define APP_LOG_MAX  (1024 * 1024)
#define BUSY_FILE    "/tmp/flashing"            // a chip is being written, that takes long
#define SAVED_FILE   "/tmp/start-log.saved"     // by save_start_log.sh
#define LOG_X        32
#define LOG_Y        24
#define LOG_ROWS     25
#define LOG_COLUMNS  76
#define LETTER       16
#define ROW_H        20
#define INPUTS       10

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

static void fill(uint32_t *screen, int y1, int y2) {
    for (int i = y1 * WIDTH; i < y2 * WIDTH; i++)
        screen[i] = 0xFF000000;
}

static void draw_text(uint32_t *screen, int x, int y, uint32_t color, const char *text) {
    for (; *text && x + LETTER <= WIDTH; text++, x += LETTER)
        for (int i = 0; i < LETTER * LETTER; i++)
            if (font[*text - ' '][i / LETTER / 2] & 128 >> i % LETTER / 2)
                screen[(y + i / LETTER) * WIDTH + x + i % LETTER] = color;
}

static char rows[LOG_ROWS][LOG_COLUMNS + 1]; // a ring
static int row, column;
static bool log_changed;

static void next_row(void) {
    row = (row + 1) % LOG_ROWS;
    column = 0;
    rows[row][0] = 0;
}

static void add_log(const char *text, int len) {
    for (int i = 0; i < len; i++) {
        const unsigned char c = text[i];
        if (c == '\n') {
            if (column)
                next_row();
            continue;
        }
        if (c == '\r')
            continue;
        if (column == LOG_COLUMNS)
            next_row();
        rows[row][column++] = c < ' ' || c > '~' ? ' ' : c;
        rows[row][column] = 0;
    }
    log_changed = true;
}

static void read_kernel_log(void) {
    static int fd = -1;
    char buf[8192];
    if (fd < 0 && (fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK)) < 0)
        return;
    for (int i = 0; i < 200; i++) {
        const int len = read(fd, buf, sizeof(buf) - 1);
        if (len <= 0)
            break;
        buf[len] = 0;
        // 6,339,5140900,-;message
        const char *text = strchr(buf, ';');
        if (!text)
            continue;
        if (column)
            next_row();
        add_log(text + 1, strcspn(text, "\n"));
    }
}

static void read_app_log(void) {
    static int fd = -1;
    char buf[4096];
    if (fd < 0 && (fd = open(APP_LOG, O_RDWR)) < 0)
        return;
    const int len = read(fd, buf, sizeof(buf));
    if (len > 0)
        add_log(buf, len);
    else if (lseek(fd, 0, SEEK_CUR) > APP_LOG_MAX && !ftruncate(fd, 0)) // it is in memory
        lseek(fd, 0, SEEK_SET);
}

static void draw_log(uint32_t *screen) {
    fill(screen, LOG_Y, LOG_Y + LOG_ROWS * ROW_H);
    for (int i = 0; i < LOG_ROWS; i++)
        draw_text(screen, LOG_X, LOG_Y + i * ROW_H, 0xFFD9D9D9, rows[(row + 1 + i) % LOG_ROWS]);
    log_changed = false;
}

// the drivers of the dial and the buttons are loaded while this is running
static bool was_touched(void) {
    static int fds[INPUTS];
    static int opened_at = -1000;
    bool touched = false;
    struct input_event e;

    if (now_ms() - opened_at > 250) {
        opened_at = now_ms();
        for (int i = 0; i < INPUTS; i++) {
            char name[32];
            snprintf(name, sizeof(name), "/dev/input/event%d", i);
            if (fds[i] <= 0)
                fds[i] = open(name, O_RDONLY | O_NONBLOCK);
        }
    }
    for (int i = 0; i < INPUTS; i++)
        while (fds[i] > 0 && read(fds[i], &e, sizeof(e)) == sizeof(e))
            touched |= e.type == EV_REL || (e.type == EV_KEY && e.value == 1);
    return touched;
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
    int filled = 0, quiet_since = start, drawn_at = 0, shown_message = 0;
    bool show_log = false;
    while (!stop) {
        const int now = now_ms();
        // never gets full if this start takes longer than the last one
        const float t = (now - on) / wait;
        const int next = BAR_W * (t < .9f ? t : .97f - .07f * expf((.9f - t) / .07f));
        if (next != filled)
            draw_bar(pixels, filled = next);

        read_kernel_log();
        read_app_log();
        if (!show_log && was_touched()) {
            show_log = log_changed = true;
            fill(pixels, 0, BAR_Y);
        }
        if (show_log && log_changed && now - drawn_at > 50) {
            draw_log(pixels);
            fb_sync(&fb);
            drawn_at = now;
        }

        if (fs_file_exists(BUSY_FILE))
            quiet_since = now;
        if (!shown_message && now - quiet_since > TIME_MAX) {
            shown_message = 1;
            system_exec("/mnt/app/script/save_start_log.sh > /dev/null 2>&1 &");
            draw_text(pixels, 384, BAR_Y + 40, 0xFFD9D9D9, "The start seems to be stuck.");
            draw_text(pixels, 384, BAR_Y + 68, 0xFFD9D9D9, "Turn the goggles off and on.");
            fb_sync(&fb);
        } else if (shown_message == 1 && fs_file_exists(SAVED_FILE)) {
            shown_message = 2;
            draw_text(pixels, 384, BAR_Y + 96, 0xFF909090, "start-log.txt is on the SD card.");
            fb_sync(&fb);
        }
        usleep(8000);
    }

    draw_bar(pixels, BAR_W);
    const int end = now_ms();
    if (abs(end - start - last) > 300)
        fs_printf(TIME_FILE, "%d", end - start);
    fs_printf("/tmp/splash.log", "start %d\nscreen on %d\nmenu ready %d\nexpected %d\n", start, on, end, last);
    fs_printf(SPLASH_DONE_FILE, "1");
    return 0;
}
