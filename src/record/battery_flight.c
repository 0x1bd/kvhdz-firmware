#include "battery_flight.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LOWEST_VOLTS  2.5f
#define FLYING_AMPS   .8f
#define SAME_AMPS     3 // seconds, only the page after landing stays the same for so long
#define PAUSE         4   // seconds
#define SHORTEST      10
#define SMOOTHING     .3f // Betaflight smooths the voltage more than the current
#define OLDEST_AMPS   .6f // seconds
#define MIN_ROWS      100
#define MIN_SPREAD    .5f // amps
#define PIECE         5   // seconds
#define MAX_DIFFERENT .35f
#define TERMS         4
#define TYPICAL_OHMS  .04f
#define ENDS          9 // readings
#define MOST_FLIGHTS  30
#define MAH_WINDOW    4   // seconds before and after, to get amps from the mAh
#define MAH_EARLY     3   // seconds that such amps start too early and end too late
#define MAH_ENDS      5   // seconds
#define STATS_PAGE    6 // seconds without numbers, a lost signal ends the recording earlier

typedef struct {
    double x[TERMS], volts;
    float time;
    bool use;
} row_t;

static float median(float *v, int n) {
    for (int i = 1; i < n; i++)
        for (int k = i; k > 0 && v[k] < v[k - 1]; k--) {
            const float t = v[k];
            v[k] = v[k - 1], v[k - 1] = t;
        }
    return v[n / 2];
}

typedef enum { VOLTS,
               AMPS,
               MAH } kind_t;

static float value_of(const battery_sample_t *s, kind_t kind) {
    return kind == VOLTS ? s->volts : kind == AMPS ? s->amps : s->mah;
}

// single wrong digits stand out from their neighbours
static float checked(const battery_sample_t *s, int count, int i, kind_t kind) {
    static const float most[] = {.12f, 5, 15};
    float near[7];
    int n = 0;
    const float value = value_of(&s[i], kind);
    if (value < (kind == VOLTS ? LOWEST_VOLTS : 0))
        return -1;
    for (int k = i - 3; k <= i + 3; k++)
        if (k >= 0 && k < count && fabsf(s[k].time - s[i].time) < 1.5f && value_of(&s[k], kind) >= 0)
            near[n++] = value_of(&s[k], kind);
    if (n < 3 || fabsf(value - median(near, n)) > most[kind])
        return -1;
    return value;
}

static bool solve(const row_t *rows, int count, int piece, double *out) {
    double m[TERMS][TERMS + 1] = {{0}};
    for (int i = 0; i < count; i++) {
        if (!rows[i].use || (piece >= 0 && ((int)(rows[i].time / PIECE) & 1) != piece))
            continue;
        for (int a = 0; a < TERMS; a++) {
            for (int b = 0; b < TERMS; b++)
                m[a][b] += rows[i].x[a] * rows[i].x[b];
            m[a][TERMS] += rows[i].x[a] * rows[i].volts;
        }
    }
    for (int i = 0; i < TERMS; i++) {
        int best = i;
        for (int k = i + 1; k < TERMS; k++)
            if (fabs(m[k][i]) > fabs(m[best][i]))
                best = k;
        if (fabs(m[best][i]) < 1e-9)
            return false;
        for (int c = 0; c <= TERMS; c++) {
            const double t = m[i][c];
            m[i][c] = m[best][c], m[best][c] = t;
        }
        for (int k = 0; k < TERMS; k++) {
            const double f = k == i ? 0 : m[k][i] / m[i][i];
            for (int c = 0; f != 0 && c <= TERMS; c++)
                m[k][c] -= f * m[i][c];
        }
    }
    for (int i = 0; i < TERMS; i++)
        out[i] = m[i][TERMS] / m[i][i];
    return true;
}

static double error_of(const row_t *row, const double *k) {
    double v = -row->volts;
    for (int i = 0; i < TERMS; i++)
        v += k[i] * row->x[i];
    return fabs(v);
}

// The mAh that Betaflight has counted, -1 = not readable at the start or the end
static float counted(const battery_sample_t *s, int count) {
    float first = -1, last = -1, last_time = 0;
    for (int i = 0; i < count; i++) {
        const float mah = checked(s, count, i, MAH);
        if (mah < 0)
            continue;
        if (first < 0 && s[i].time - s[0].time > MAH_ENDS)
            return -1;
        first = first < 0 ? mah : first;
        last = mah, last_time = s[i].time;
    }
    return first >= 0 && s[count - 1].time - last_time <= MAH_ENDS ? fmaxf(last - first, 0) : -1;
}

static void measure(const battery_sample_t *s, int count, bool from_mah, battery_flight_t *flight) {
    row_t *rows = malloc(count * sizeof(row_t));
    float amps = -1, amps_time = 0, smooth = -1, last = s[0].time;
    double k[TERMS], sum = 0, squares = 0;
    int n = 0, used = 0;

    flight->used = flight->resistance = flight->full = 0;
    flight->lowest = 99;
    if (!rows)
        return;
    for (int i = 0; i < count; i++) {
        const float a = checked(s, count, i, AMPS), v = checked(s, count, i, VOLTS), dt = s[i].time - last;
        const float before = amps;
        last = s[i].time;
        if (a >= 0) {
            if (before >= 0)
                flight->used += (a + before) / 2 * (s[i].time - amps_time) / 3.6f;
            amps = a, amps_time = s[i].time;
        }
        if (amps < 0)
            continue;
        smooth = smooth < 0 ? amps : smooth + (amps - smooth) * (1 - expf(-dt / SMOOTHING));
        if (v < 0)
            continue;
        flight->lowest = fminf(flight->lowest, v);
        if (s[i].time - amps_time > OLDEST_AMPS)
            continue;
        const double q = flight->used / 50;
        rows[n++] = (row_t){{1, q, q * q, smooth}, v, s[i].time - s[0].time, true};
    }

    const float mah = counted(s, count);
    if (mah >= 0)
        flight->used = mah;
    if (from_mah) // these amps are too slow for the resistance
        goto done;

    // twice: the second time without the readings that don't fit
    for (int round = 0; round < 3 && n >= MIN_ROWS; round++) {
        if (!solve(rows, n, -1, k))
            goto done;
        double all = 0;
        for (int i = 0; i < n; i++)
            all += fmin(error_of(&rows[i], k), .1);
        used = 0, sum = squares = 0;
        for (int i = 0; i < n; i++) {
            rows[i].use = error_of(&rows[i], k) < fmax(.03, 3 * all / n);
            if (rows[i].use)
                used++, sum += rows[i].x[3], squares += rows[i].x[3] * rows[i].x[3];
        }
    }
    if (used < MIN_ROWS)
        goto done;
    flight->full = k[0];
    double even[TERMS], odd[TERMS];
    const double spread = sqrt(fmax(0, squares / used - sum / used * sum / used));
    if (spread < MIN_SPREAD || k[3] >= 0 || !solve(rows, n, 0, even) || !solve(rows, n, 1, odd))
        goto done;
    if (fabs(even[3] - odd[3]) < MAX_DIFFERENT * -k[3])
        flight->resistance = -k[3] * 1000;
done:
    free(rows);
}

static bool is_flying(const battery_sample_t *s, int count, int i, bool from_mah) {
    if (s[i].amps < FLYING_AMPS)
        return false;
    if (from_mah) // stay the same after landing too, but then these amps are 0
        return true;
    int from = i, to = i;
    while (from > 0 && (s[from - 1].amps < 0 || s[from - 1].amps == s[i].amps) && s[i].time - s[from].time <= SAME_AMPS)
        from--;
    while (to < count - 1 && (s[to + 1].amps < 0 || s[to + 1].amps == s[i].amps) && s[to].time - s[i].time <= SAME_AMPS)
        to++;
    int same = 0;
    for (int k = from; k <= to; k++)
        same += s[k].amps == s[i].amps;
    return s[to].time - s[from].time < SAME_AMPS || same < 6;
}

static int find_flights(const battery_sample_t *s, int count, bool from_mah, battery_flight_t *flights, int most) {
    int found = 0, from = -1, to = -1;
    for (int i = 0; i <= count && found < most; i++) {
        const bool flying = i < count && is_flying(s, count, i, from_mah);
        if (from >= 0 && (i == count || (flying && s[i].time - s[to].time > PAUSE))) {
            if (s[to].time - s[from].time >= SHORTEST) {
                flights[found].start = s[from].time + (from_mah && from > 0 ? MAH_EARLY : 0);
                flights[found].end = s[to].time - (from_mah && to < count - 1 ? MAH_EARLY : 0);
                measure(s + from, to - from + 1, from_mah, &flights[found++]);
            }
            from = -1;
        }
        if (flying) {
            if (from < 0)
                from = i;
            to = i;
        }
    }
    return found;
}

// Fills in the amps when the OSD only has the mAh. Returns NULL if it has both
static battery_sample_t *amps_from_mah(const battery_sample_t *s, int count) {
    int amps = 0, mah = 0;
    for (int i = 0; i < count; i++)
        amps += s[i].amps >= 0, mah += s[i].mah >= 0;
    battery_sample_t *out = amps * 4 < mah ? malloc(count * sizeof(*s)) : NULL;
    if (!out)
        return NULL;
    memcpy(out, s, count * sizeof(*s));
    for (int i = 0; i < count; i++)
        out[i].mah = checked(s, count, i, MAH);
    for (int i = 0, from = 0, to = 0; i < count; i++) {
        while (s[i].time - s[from].time > MAH_WINDOW)
            from++;
        while (to < count - 1 && s[to + 1].time - s[i].time <= MAH_WINDOW)
            to++;
        int a = from, b = to;
        while (a < b && out[a].mah < 0)
            a++;
        while (b > a && out[b].mah < 0)
            b--;
        const float seconds = s[b].time - s[a].time;
        out[i].amps = seconds < MAH_WINDOW / 2 ? -1 : fmaxf(out[b].mah - out[a].mah, 0) * 3.6f / seconds;
    }
    return out;
}

int battery_flights(const battery_sample_t *s, int count, battery_flight_t *flights, int most) {
    battery_sample_t *filled = amps_from_mah(s, count);
    const int found = find_flights(filled ? filled : s, count, filled, flights, most);
    free(filled);
    return found;
}

static float resting_volts(const battery_sample_t *s, int count, bool at_end, float ohms) {
    float near[ENDS], amps = 0;
    int n = 0;
    for (int i = 0; i < count && n < ENDS; i++) {
        const int k = at_end ? count - 1 - i : i;
        const float v = checked(s, count, k, VOLTS);
        if (s[k].amps >= 0)
            amps = s[k].amps;
        if (v >= 0)
            near[n++] = v + amps * ohms;
    }
    return n ? median(near, n) : 0;
}

static bool sum_up(const battery_sample_t *s, int count, bool from_mah, battery_use_t *use) {
    battery_flight_t flights[MOST_FLIGHTS];
    const int found = find_flights(s, count, from_mah, flights, MOST_FLIGHTS);
    float measured = 0;

    memset(use, 0, sizeof(*use));
    use->lowest = 99;
    for (int i = 0; i < found; i++) {
        const float seconds = flights[i].end - flights[i].start;
        use->seconds += seconds;
        use->used += flights[i].used;
        use->lowest = fminf(use->lowest, flights[i].lowest);
        if (flights[i].resistance > 0)
            use->resistance += flights[i].resistance * seconds, measured += seconds;
    }
    if (measured > 0)
        use->resistance /= measured;
    const float ohms = use->resistance > 0 ? use->resistance / 1000 : TYPICAL_OHMS;
    use->first = resting_volts(s, count, false, ohms);
    use->last = resting_volts(s, count, true, ohms);
    for (int i = count - 1; i >= 0; i--) {
        const float amps = checked(s, count, i, AMPS);
        if (amps >= 0) {
            use->landed = amps < FLYING_AMPS || s[count - 1].time - s[i].time > STATS_PAGE;
            break;
        }
    }
    return found && use->lowest < 99 && use->first > 0;
}

bool battery_use(const battery_sample_t *s, int count, battery_use_t *use) {
    battery_sample_t *filled = amps_from_mah(s, count);
    const bool flown = sum_up(filled ? filled : s, count, filled, use);
    free(filled);
    return flown;
}
