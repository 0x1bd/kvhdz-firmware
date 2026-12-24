#include "tp2825.h"

#if HDZBOXPRO

#include "core/common.hh"
#include "driver/gpio.h"
#include "hardware.h"
#include "i2c.h"
#include <log/log.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

uint8_t orbit_x = 0, orbit_y = 0;
uint8_t orbit_move = 0;

#define FILTER_REG_NUM 6

// The registers follow the Renesas TW99xx video decoders
static const uint8_t filter_regs[FILTER_REG_NUM] = {0x12, 0x17, 0x26, 0x28, 0x2C, 0x33};
static uint8_t filter_base[FILTER_REG_NUM];
static bool filter_ready = false;

typedef struct {
    uint8_t mask;
    uint8_t value;
} filter_field_t;

// Keep the picture from rolling: ride through more missed hsyncs, count the
// lines instead of searching for vsync, let go of the vertical lock as late as
// possible and don't take short noise for a vsync. These would also keep a wrong
// lock, so they are only used while holding a picture (see TP2825_Set_Hold).
#define HOLD_HSYNC(count) {0xF0, (count) << 4}
#define HOLD_VSYNC        {0x39, 0x31}

static const filter_field_t filter_fields[TP2825_FILTER_COUNT][FILTER_REG_NUM] = {
    // 12: sharpness, 17: vertical peaking, 26: missed hsyncs, 28: vertical lock,
    // 2C: horizontal peaking, 33: noise reduction
    [TP2825_FILTER_NORMAL] = {{0x00, 0x00}, {0x00, 0x00}, HOLD_HSYNC(8), HOLD_VSYNC, {0x00, 0x00}, {0x00, 0x00}},
    [TP2825_FILTER_SOFT] = {{0x0F, 0x00}, {0x07, 0x00}, HOLD_HSYNC(8), HOLD_VSYNC, {0x0F, 0x03}, {0x30, 0x20}},
    [TP2825_FILTER_SHARP] = {{0x0F, 0x04}, {0x07, 0x03}, HOLD_HSYNC(8), HOLD_VSYNC, {0x0F, 0x0C}, {0x00, 0x00}},
    [TP2825_FILTER_RANGE] = {{0x0F, 0x00}, {0x07, 0x00}, HOLD_HSYNC(12), HOLD_VSYNC, {0x0F, 0x00}, {0x30, 0x30}},
    [TP2825_FILTER_STOCK] = {{0x00, 0x00}, {0x00, 0x00}, {0x00, 0x00}, {0x00, 0x00}, {0x00, 0x00}, {0x00, 0x00}},
};

static pthread_mutex_t filter_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint8_t filter_current = TP2825_FILTER_NORMAL;
static uint8_t free_run = 0; // 0x33[7:6], 0=auto, 2=60Hz, 3=50Hz

// Remember the power on values, a filter only changes single fields of them
static void filter_init() {
    // reads return 0 on error, so make sure we get back what was just written
    filter_ready = I2C_Read(ADDR_TP2825, 0x14) == 0x80 && I2C_Read(ADDR_TP2825, 0x2C) == 0x28;
    if (!filter_ready) {
        LOGE("TP2825 readback failed, filters disabled");
        return;
    }

    for (int i = 0; i < FILTER_REG_NUM; i++) {
        filter_base[i] = I2C_Read(ADDR_TP2825, filter_regs[i]);
        LOGI("TP2825 reg %02x = %02x", filter_regs[i], filter_base[i]);
    }
}

static void filter_write() {
    if (!filter_ready)
        return;

    for (int i = 0; i < FILTER_REG_NUM; i++) {
        const filter_field_t *field = &filter_fields[filter_current][i];
        const bool is_sync = filter_regs[i] == 0x26 || filter_regs[i] == 0x28;
        uint8_t value = filter_base[i];
        if (!is_sync || free_run)
            value = (value & ~field->mask) | field->value;
        if (filter_regs[i] == 0x33 && free_run && filter_current != TP2825_FILTER_STOCK)
            value = (value & 0x3F) | (free_run << 6);
        I2C_Write(ADDR_TP2825, filter_regs[i], value);
    }
}

void TP2825_Set_Filter(uint8_t filter) {
    pthread_mutex_lock(&filter_mutex);
    filter_current = filter < TP2825_FILTER_COUNT ? filter : TP2825_FILTER_NORMAL;
    filter_write();
    pthread_mutex_unlock(&filter_mutex);
    LOGI("TP2825 filter: %d", filter_current);
}

// Hold the picture and keep the field rate of the camera when the signal drops
void TP2825_Set_Hold(bool hold, bool is_pal) {
    pthread_mutex_lock(&filter_mutex);
    free_run = hold ? (is_pal ? 3 : 2) : 0;
    filter_write();
    pthread_mutex_unlock(&filter_mutex);
    LOGI("TP2825 hold: %d, is_pal=%d", hold, is_pal);
}

void TP2825_orbit(int orbit_setting) {
    static int orbit_level = 0;

    if (orbit_setting > 0 && orbit_x > 0 && orbit_y > 0) {

        if (orbit_level != orbit_setting) {
            orbit_level = orbit_setting;
            orbit_move = 0;
        }

        switch (orbit_move) {
        case 0:
            I2C_Write(ADDR_TP2825, 0x0A, orbit_x);
            I2C_Write(ADDR_TP2825, 0x08, orbit_y);
            orbit_move = 1;
            break;
        case 1:
            if (orbit_level > 1) {
                I2C_Write(ADDR_TP2825, 0x0A, orbit_x + 1);
                I2C_Write(ADDR_TP2825, 0x08, orbit_y + 1);
            } else {
                I2C_Write(ADDR_TP2825, 0x0A, orbit_x);
                I2C_Write(ADDR_TP2825, 0x08, orbit_y + 1);
            }
            orbit_move = 2;
            break;
        case 2:
            if (orbit_level > 1) {
                I2C_Write(ADDR_TP2825, 0x0A, orbit_x + 2);
                I2C_Write(ADDR_TP2825, 0x08, orbit_y);
            } else {
                I2C_Write(ADDR_TP2825, 0x0A, orbit_x + 1);
                I2C_Write(ADDR_TP2825, 0x08, orbit_y + 1);
            }
            orbit_move = 3;
            break;
        case 3:
            if (orbit_level > 1) {
                I2C_Write(ADDR_TP2825, 0x0A, orbit_x + 1);
                I2C_Write(ADDR_TP2825, 0x08, orbit_y - 1);
            } else {
                I2C_Write(ADDR_TP2825, 0x0A, orbit_x + 1);
                I2C_Write(ADDR_TP2825, 0x08, orbit_y);
            }
            orbit_move = 0;
            break;
        default:
            orbit_move = 0;
            break;
        }
    }
}

void TP2825_close() {
    gpio_set(GPIO_TP2825_RSTB, 0);
    LOGI("TP2825 close");
}

void TP2825_open() {
    gpio_set(GPIO_TP2825_RSTB, 1);
    LOGI("TP2825 open");
}

void TP2825_init(bool is_av_in, bool is_pal) {
    TP2825_close();
    usleep(1000);
    TP2825_open();
    usleep(1000);

    I2C_Write(ADDR_TP2825, 0x02, is_av_in ? 0x44 : 0x40);
    I2C_Write(ADDR_TP2825, 0x03, 0x25);
    I2C_Write(ADDR_TP2825, 0x05, 0x77);

    if (is_pal) {
        I2C_Write(ADDR_TP2825, 0x07, 0x12);
        I2C_Write(ADDR_TP2825, 0x08, orbit_y = 0x18);
        I2C_Write(ADDR_TP2825, 0x09, 0x20);
        I2C_Write(ADDR_TP2825, 0x0A, orbit_x = 0x10);
        I2C_Write(ADDR_TP2825, 0x0B, 0xD0);
    } else {
        I2C_Write(ADDR_TP2825, 0x07, 0x02);
        I2C_Write(ADDR_TP2825, 0x08, orbit_y = 0x12);
        I2C_Write(ADDR_TP2825, 0x09, 0xF0);
        I2C_Write(ADDR_TP2825, 0x0A, orbit_x = 0x10);
        I2C_Write(ADDR_TP2825, 0x0B, 0xD0);
    }
    orbit_move = 0;

    I2C_Write(ADDR_TP2825, 0x10, 0x10); // brightness
    I2C_Write(ADDR_TP2825, 0x11, 0x48); // contrast
    I2C_Write(ADDR_TP2825, 0x2C, 0x28); // horizontal sharpness
    I2C_Write(ADDR_TP2825, 0x13, 0x80); // hue
    I2C_Write(ADDR_TP2825, 0x14, 0x80); // saturation
    I2C_Write(ADDR_TP2825, 0x17, 0x31); // vertical sharpness

    I2C_Write(ADDR_TP2825, 0x25, 0x28);

    I2C_Write(ADDR_TP2825, 0x06, 0x80);

    filter_init();

    LOGI("TP2825 init: is_av_in=%d, is_pal=%d", is_av_in, is_pal);
}

void TP2825_Switch_Mode(bool is_pal) {
    if (is_pal) {
        I2C_Write(ADDR_TP2825, 0x07, 0x12);
        I2C_Write(ADDR_TP2825, 0x08, orbit_y = 0x18);
        I2C_Write(ADDR_TP2825, 0x09, 0x20);
        I2C_Write(ADDR_TP2825, 0x0A, orbit_x = 0x10);
        I2C_Write(ADDR_TP2825, 0x0B, 0xD0);
    } else {
        I2C_Write(ADDR_TP2825, 0x07, 0x02);
        I2C_Write(ADDR_TP2825, 0x08, orbit_y = 0x12);
        I2C_Write(ADDR_TP2825, 0x09, 0xF0);
        I2C_Write(ADDR_TP2825, 0x0A, orbit_x = 0x10);
        I2C_Write(ADDR_TP2825, 0x0B, 0xD0);
    }

    I2C_Write(ADDR_TP2825, 0x06, 0x80);
    orbit_move = 0;
}

void TP2825_Switch_CH(bool is_av_in) {
    I2C_Write(ADDR_TP2825, 0x02, is_av_in ? 0x44 : 0x40);
    I2C_Write(ADDR_TP2825, 0x06, 0x80);

    LOGI("TP2825 switch channel: %d", is_av_in);
}

void TP2825_Set_Clamp(int idx) {}
void TP2825_Set_Pclk(uint8_t inv) {}

#endif
