#include "core/antenna_tracker.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

#define CRSF_GPS     0x02
#define READ_MS      200
#define BACKPACK_MS  15000 // the OSD is only used if the backpack sends nothing
#define STEADY_MS    5000
#define STEADY_M     5
#define MIN_DISTANCE 15
#define MIN_SATS     5

typedef struct {
    int32_t lat, lon; // degrees * 1e7
} point_t;

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static point_t drone, home, steady;
static bool has_drone, has_home, has_steady, centered;
static uint32_t steady_since, backpack_at;
static bool has_backpack;
static float north; // head direction that points north

static uint32_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void offset_m(point_t from, point_t to, double *east, double *north_m) {
    int64_t lon = (int64_t)to.lon - from.lon;
    if (lon > 1800000000)
        lon -= 3600000000;
    if (lon < -1800000000)
        lon += 3600000000;
    *north_m = ((int64_t)to.lat - from.lat) * 0.0111319;
    *east = lon * 0.0111319 * cos(from.lat * 1e-7 * M_PI / 180);
}

static double distance(point_t a, point_t b) {
    double x, y;
    offset_m(a, b, &x, &y);
    return hypot(x, y);
}

static float bearing(void) {
    double x, y;
    offset_m(home, drone, &x, &y);
    return atan2(x, y) * 180 / M_PI;
}

static bool is_valid(point_t p) {
    return (p.lat || p.lon) && abs(p.lat) <= 900000000 && abs(p.lon) <= 1800000000;
}

// The first place it stays at is where the pilot is
static void set_drone(point_t p, uint32_t now) {
    drone = p;
    has_drone = true;
    if (has_home)
        return;
    if (!has_steady || distance(steady, p) > STEADY_M) {
        steady = p;
        steady_since = now;
        has_steady = true;
    } else if (now - steady_since >= STEADY_MS) {
        home = p;
        has_home = true;
    }
}

static int32_t big_endian(const uint8_t *b) {
    return (int32_t)((uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]);
}

void tracker_crsf(const uint8_t *frame, int size) {
    if (size < 19 || frame[2] != CRSF_GPS || frame[17] < MIN_SATS)
        return;
    const point_t p = {big_endian(frame + 3), big_endian(frame + 7)};
    if (!is_valid(p))
        return;
    pthread_mutex_lock(&mutex);
    backpack_at = now_ms();
    has_backpack = true;
    set_drone(p, backpack_at);
    pthread_mutex_unlock(&mutex);
}

// Like 54.3212345, INAV has digits with half of the dot in them
static bool read_number(const uint16_t *c, int count, int max, int32_t *value) {
    int i = 0, digits = 0, decimals = -1;
    int64_t n = 0;
    while (i < count && c[i] == ' ')
        i++;
    const bool negative = i < count && c[i] == '-';
    i += negative;
    for (; i < count && decimals < 7; i++) {
        int digit;
        bool dot_after = false;
        if (c[i] == '.' && decimals < 0 && digits) {
            decimals = 0;
            continue;
        } else if (c[i] >= '0' && c[i] <= '9') {
            digit = c[i] - '0';
        } else if (c[i] >= 0xA1 && c[i] <= 0xAA && decimals < 0) {
            digit = c[i] - 0xA1;
            dot_after = true;
        } else if (c[i] >= 0xB1 && c[i] <= 0xBA && decimals == 0) {
            digit = c[i] - 0xB1;
        } else {
            break;
        }
        n = n * 10 + digit;
        digits++;
        if (decimals >= 0)
            decimals++;
        else if (digits > 3)
            return false;
        if (dot_after)
            decimals = 0;
    }
    if (decimals < 4)
        return false;
    for (; decimals < 7; decimals++)
        n *= 10;
    if (n > max * 10000000LL)
        return false;
    *value = negative ? -n : n;
    return true;
}

static bool find(const uint16_t osd[HD_VMAX][HD_HMAX], const uint8_t symbols[3], int max, int32_t *value) {
    for (int y = 0; y < HD_VMAX; y++)
        for (int x = 0; x < HD_HMAX - 1; x++)
            for (int i = 0; i < 3; i++)
                if (osd[y][x] == symbols[i] && read_number(&osd[y][x + 1], HD_HMAX - x - 1, max, value))
                    return true;
    return false;
}

void tracker_read_osd(const uint16_t osd[HD_VMAX][HD_HMAX], uint32_t now) {
    static const uint8_t lat[] = {0x89, 0x03, 0xA6}, lon[] = {0x98, 0x04, 0xA7}; // Betaflight, INAV, ArduPilot
    static uint32_t read_at;
    static point_t last;
    point_t p;
    if (now - read_at < READ_MS)
        return;
    read_at = now;
    if (!find(osd, lat, 90, &p.lat) || !find(osd, lon, 180, &p.lon) || !is_valid(p))
        return;
    const bool same = distance(last, p) < 100; // one wrong character can be far away
    last = p;
    pthread_mutex_lock(&mutex);
    if (same && !(has_backpack && now_ms() - backpack_at < BACKPACK_MS))
        set_drone(p, now_ms());
    pthread_mutex_unlock(&mutex);
}

static tracker_state_t state(void) {
    if (!has_drone)
        return TRACKER_NO_GPS;
    if (centered)
        return TRACKER_ON;
    return has_home && distance(home, drone) >= MIN_DISTANCE ? TRACKER_UNCENTERED : TRACKER_NEAR;
}

tracker_state_t tracker_get_state(void) {
    pthread_mutex_lock(&mutex);
    const tracker_state_t s = state();
    pthread_mutex_unlock(&mutex);
    return s;
}

int tracker_get_angle(float head) {
    pthread_mutex_lock(&mutex);
    const float angle = distance(home, drone) < 1 ? 0 : bearing() - (head - north);
    pthread_mutex_unlock(&mutex);
    return lroundf(remainderf(angle, 360));
}

bool tracker_center(float head) {
    pthread_mutex_lock(&mutex);
    const bool ok = has_drone && has_home && distance(home, drone) >= MIN_DISTANCE;
    if (ok) {
        north = head - bearing();
        centered = true;
    }
    pthread_mutex_unlock(&mutex);
    return ok;
}

bool tracker_has_home(void) { return has_home; }

bool tracker_set_home(void) {
    pthread_mutex_lock(&mutex);
    if (has_drone) {
        home = drone;
        has_home = true;
        centered = false;
    }
    const bool ok = has_drone;
    pthread_mutex_unlock(&mutex);
    return ok;
}
