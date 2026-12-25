#include "ui/menu_scan.h"

#ifdef HDZBOXPRO

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

#include "core/common.hh"
#include "core/osd.h"
#include "core/scan.h"
#include "core/settings.h"
#include "driver/dm6302.h"
#include "driver/hardware.h"
#include "driver/rtc6715.h"
#include "ui/page_common.h"

#define SETTLE_US 25000

static atomic_bool wanted, busy;
static atomic_int rounds;
static _Atomic float raw[ANALOG_CHANNEL_NUM];

typedef struct {
    source_t source;
    int band, bw;
} target_t;

static target_t target(void) {
    return (target_t){g_source_info.source, g_setting.source.hdzero_band, g_setting.source.hdzero_bw};
}

static bool same(const target_t *t) {
    const target_t now = target();
    return wanted && now.source == t->source && now.band == t->band && now.bw == t->bw;
}

static float measure(const target_t *t, int ch) {
#ifdef EMULATOR_BUILD
    usleep(20000);
    if (t->source == SOURCE_HDZERO)
        return ch == 0 ? .8f : .05f;
    const float a = analog_channel_freq(ch + 1) - 5658, b = analog_channel_freq(ch + 1) - 5802;
    return 1600 + 480 * expf(-a * a / 225) + 280 * expf(-b * b / 169);
#else
    if (t->source == SOURCE_HDZERO) {
        uint8_t gain;
        bool valid;
        scan_channel(t->band, ch, &gain, &valid);
        const float g = gain < 30 ? gain / 30.f : 1;
        return valid ? .5f + .5f * g : .2f * g;
    }
    rtc6715.set_ch(ch);
    usleep(SETTLE_US);
    return rtc6715_get_rssi();
#endif
}

static void *scan_thread(void *arg) {
    static target_t last = {-1, 0, 0};

    setpriority(PRIO_PROCESS, 0, 10); // only this thread, drawing goes first

    for (;;) {
        busy = true;
        const target_t t = target();
        if (!same(&t)) {
            busy = false;
            usleep(20000);
            continue;
        }

        if (t.source != last.source || t.band != last.band) {
            for (int i = 0; i < ANALOG_CHANNEL_NUM; i++)
                raw[i] = -1;
            rounds = 0;
        }
        last = t;

        const bool analog = t.source == SOURCE_AV_MODULE;
        if (analog)
            rtc6715.init(1, 0);
        else
            HDZero_open(t.bw);

        const int count = analog ? ANALOG_CHANNEL_NUM : HDZERO_CHANNEL_NUM;
        while (same(&t)) {
            int i = 0;
            for (; i < count && same(&t); i++)
                raw[i] = measure(&t, i);
            rounds += i == count;
        }

        if (analog)
            rtc6715.init(0, 0);
        else
            HDZero_Close();
    }
    return NULL;
}

void menu_scan_run(bool on) {
    static bool started = false;

    wanted = on;
    if (on && !started) {
        pthread_t pid;
        started = pthread_create(&pid, NULL, scan_thread, NULL) == 0;
    }
}

void menu_scan_stop(void) {
    wanted = false;
    while (busy)
        usleep(2000);
}

int menu_scan_rounds(void) {
    return rounds;
}

float menu_scan_level(int channel) {
    const float v = raw[channel - 1];
    if (v < 0 || g_source_info.source == SOURCE_HDZERO)
        return v;

    // the voltage range differs between receivers, so the quietest channel is zero
    float low = v, high = v;
    for (int i = 0; i < ANALOG_CHANNEL_NUM; i++) {
        const float r = raw[i];
        if (r < 0)
            continue;
        low = fminf(low, r);
        high = fmaxf(high, r);
    }
    const float range = abs(g_setting.analog_rssi.calib_max - g_setting.analog_rssi.calib_min);
    return (v - low) / fmaxf(high - low, fmaxf(range, 200));
}

#endif
