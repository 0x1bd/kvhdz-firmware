#include "core/battery_text.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

#include "core/common.hh"
#include "core/msp_displayport.h"
#include "core/settings.h"
#include "ui/page_common.h"
#include "driver/dm5680.h"
#include "util/time.h"

#define VOLT      0x06 // symbols of Betaflight
#define AMP       0x9A
#define MAH       0x07
#define PERIOD_MS 250
#define LOST_MS   4000
#define MOST      (4 * 3600) // one hour

typedef struct {
    int row, column; // of the symbol, column 0 = not there
} place_t;

static battery_sample_t samples[MOST];
static int count = 0;
static uint32_t started_at, valid_at;
static bool running = false, placed = false;
static place_t volts_at, amps_at, mah_at;
static battery_use_t finished;
static bool has_finished = false;
static volatile bool calculating = false; // the thread has the samples and the result

// Betaflight takes the second half of the font for warnings, with the same characters
static int char_at(int row, int column) {
    return fc_osd[row][column] & 0xFF;
}

static float number_before(place_t p, int symbol) {
    float value = 0, unit = 1, parts = 0;
    bool any = false;
    if (!p.column || char_at(p.row, p.column) != symbol)
        return -1;
    if (symbol == MAH && p.column + 1 < HD_HMAX && char_at(p.row, p.column + 1) == '/') // for each km
        return -1;
    for (int i = p.column - 1; i >= 0; i--) {
        const int ch = char_at(p.row, i);
        if (ch >= '0' && ch <= '9')
            value += (ch - '0') * unit, unit *= 10, any = true;
        else if (ch == '.' && !parts)
            parts = unit;
        else
            break;
    }
    if (symbol == MAH)
        return any && !parts ? value : -1;
    return any && parts ? value / parts : -1;
}

// the voltage of the whole battery instead of one cell, if there are both
static float find(int symbol, place_t *place) {
    float most = -1;
    *place = (place_t){0, 0};
    for (int row = 0; row < HD_VMAX; row++)
        for (int column = 1; column < HD_HMAX; column++) {
            const float value = number_before((place_t){row, column}, symbol);
            if (value > most)
                most = value, *place = (place_t){row, column};
        }
    return most;
}

static void take_sample(float time) {
    if (!placed) // the page after landing has such numbers too, so they must stay where they were
        placed = find(VOLT, &volts_at) > 0 && fmaxf(find(AMP, &amps_at), find(MAH, &mah_at)) >= 0;
    else if (number_before(volts_at, VOLT) > 0) { // the OSD may have come in parts
        if (!amps_at.column)
            find(AMP, &amps_at);
        if (!mah_at.column)
            find(MAH, &mah_at);
    }
    if (placed && count < MOST)
        samples[count++] = (battery_sample_t){time, number_before(volts_at, VOLT), number_before(amps_at, AMP), number_before(mah_at, MAH)};
}

// takes some time after a long flight, the OSD must not wait for it
static void *use_thread(void *arg) {
    has_finished = battery_use(samples, count, &finished);
    __sync_synchronize();
    calculating = false;
    return NULL;
}

static void calculate(void) {
    pthread_t thread;
    calculating = true;
    if (pthread_create(&thread, NULL, use_thread, NULL))
        calculating = false;
    else
        pthread_detach(thread);
}

void battery_text_update(void) {
    static uint32_t last = 0;
    const uint32_t now = time_ms();

    if (calculating || now - last < PERIOD_MS)
        return;
    last = now;
    const bool valid = g_setting.record.battery_log && g_source_info.source == SOURCE_HDZERO &&
                       (rx_status[0].rx_valid || rx_status[1].rx_valid) && !strcmp(fc_variant, "BTFL");
    if (valid) {
        if (!running) {
            running = true, placed = false;
            count = 0;
            started_at = now;
        }
        valid_at = now;
        take_sample((now - started_at) / 1000.f);
    } else if (running && now - valid_at >= LOST_MS) {
        running = false;
        calculate();
    }
}

bool battery_text_is_running(int ms) {
    return running && time_ms() - started_at >= (uint32_t)ms;
}

bool battery_text_take(battery_use_t *use) {
    if (calculating || !has_finished)
        return false;
    *use = finished;
    has_finished = false;
    return true;
}
