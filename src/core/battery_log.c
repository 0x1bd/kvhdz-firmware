#include "core/battery_log.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core/app_state.h"
#include "core/battery_text.h"
#include "core/common.hh"
#include "core/dvr.h"
#include "core/osd.h"
#include "core/settings.h"
#include "lang/language.h"
#include "record/record_definitions.h"
#include "util/time.h"

// stays when the firmware is updated
#ifndef EMULATOR_BUILD
#define LOG_FILE "/mnt/UDISK/batteries.csv"
#else
#define LOG_FILE "batteries.csv"
#endif
#define LOG_FORMAT "%d,%.0f,%.1f,%.2f,%.1f,%.2f"

#define CHECK_MS     300
#define LANDED_MS    1500
#define AIRBORNE_MS  10000 // the signal can come back
#define NEXT_MS      8000  // of the next recording
#define TOUCHED_MS   5000
#define RECENT       3 // flights
#define WORSE        1.3f
#define WORSE_BY     8 // milliohms

static battery_flight_log_t flights[BATTERY_MOST_FLIGHTS];
static int count = 0;

static bool hidden = false, visible = false;
static uint32_t ask_at = 0, touched_at = 0, recording_since = 0;
static bool was_recording = false;
static int choice = 1;

typedef struct {
    int count;
    battery_flight_log_t flights[];
} copy_t;

static pthread_mutex_t file_mutex = PTHREAD_MUTEX_INITIALIZER;
static copy_t *unsaved = NULL;
static bool saving = false;

static void write_file(const copy_t *copy) {
    FILE *file = fopen(LOG_FILE ".new", "w");
    if (!file)
        return;
    for (int i = 0; i < copy->count; i++) {
        const battery_flight_log_t *f = &copy->flights[i];
        fprintf(file, LOG_FORMAT "\n", f->number, f->seconds, f->used, f->lowest, f->resistance, f->last);
    }
    bool ok = !ferror(file) && !fflush(file) && !fsync(fileno(file));
    ok &= !fclose(file);
    // the old file stays complete until the new one is
    if (ok)
        rename(LOG_FILE ".new", LOG_FILE);
}

static void *save_thread(void *arg) {
    pthread_mutex_lock(&file_mutex);
    while (unsaved) {
        copy_t *copy = unsaved;
        unsaved = NULL;
        pthread_mutex_unlock(&file_mutex);
        write_file(copy);
        free(copy);
        pthread_mutex_lock(&file_mutex);
    }
    saving = false;
    pthread_mutex_unlock(&file_mutex);
    return NULL;
}

// The flash can take long, the OSD must not wait for it
static void save(void) {
    pthread_t thread;
    copy_t *copy = malloc(sizeof(copy_t) + sizeof(flights));
    if (!copy)
        return;
    copy->count = count;
    memcpy(copy->flights, flights, count * sizeof(flights[0]));
    pthread_mutex_lock(&file_mutex);
    free(unsaved);
    unsaved = copy;
    if (!saving && !pthread_create(&thread, NULL, save_thread, NULL)) {
        saving = true;
        pthread_detach(thread);
    }
    pthread_mutex_unlock(&file_mutex);
}

static void drop(int index) {
    memmove(&flights[index], &flights[index + 1], (--count - index) * sizeof(flights[0]));
}

static bool is_asked(void) {
    return count && flights[count - 1].number < 0;
}

// The one that came next the last time
static int suggestion(void) {
    int last = 0, before = 0;
    for (int i = count - 2; i >= 0; i--) {
        if (flights[i].number <= 0)
            continue;
        if (!last)
            last = flights[i].number;
        else if (flights[i].number == last && before)
            return before;
        before = flights[i].number;
    }
    return LV_MIN(last + 1, BATTERY_MOST_NUMBER);
}

static void ask(uint32_t wait) {
    hidden = false;
    touched_at = 0;
    ask_at = time_ms() + wait;
    choice = suggestion();
}

void battery_log_init(void) {
    char line[128];
    FILE *file = fopen(LOG_FILE, "r");
    if (!file)
        return;
    while (fgets(line, sizeof(line), file)) {
        battery_flight_log_t f;
        if (sscanf(line, "%d,%f,%f,%f,%f,%f", &f.number, &f.seconds, &f.used, &f.lowest, &f.resistance, &f.last) != 6 || f.number > BATTERY_MOST_NUMBER)
            continue;
        if (count == BATTERY_MOST_FLIGHTS)
            drop(0);
        flights[count++] = f;
    }
    fclose(file);
    if (is_asked())
        ask(0);
}

// A battery recovers a bit after landing, a charged one has much more. One from another drone can have much less.
static bool is_same_battery(const battery_flight_log_t *f, float first) {
    const int cells = LV_MAX(1, (int)ceilf(fmaxf(first, f->last) / 4.45f));
    const float more = (first - f->last) / cells;
    return more > -.15f && more < (f->last / cells > 3.9f ? .1f : .2f);
}

static void add(const battery_flight_log_t *new, float first, bool landed) {
    battery_flight_log_t *f = count ? &flights[count - 1] : NULL;
    if (f && is_same_battery(f, first)) {
        const float a = f->resistance > 0 ? f->seconds : 0, b = new->resistance > 0 ? new->seconds : 0;
        if (a + b > 0)
            f->resistance = (f->resistance * a + new->resistance * b) / (a + b);
        f->seconds += new->seconds;
        f->used += new->used;
        f->lowest = fminf(f->lowest, new->lowest);
        f->last = new->last;
    } else {
        if (is_asked())
            f->number = 0;
        if (count == BATTERY_MOST_FLIGHTS)
            drop(0);
        flights[count] = *new;
        flights[count++].number = -1;
    }
    if (is_asked())
        ask(landed ? LANDED_MS : AIRBORNE_MS);
    save();
}

static void look_for_flight(void) {
    battery_flight_log_t f = {0};
    float first;
    int landed;
    FILE *file = fopen(BATTERY_USE_FILE, "r");
    if (!file)
        return;
    const bool ok = fscanf(file, "%f,%f,%f,%f,%f,%f,%d", &f.seconds, &f.used, &f.lowest, &f.resistance, &first, &f.last, &landed) == 7;
    fclose(file);
    unlink(BATTERY_USE_FILE);
    if (ok)
        add(&f, first, landed || dvr_stopped_by_hand);
}

void battery_log_update(void) {
    static uint32_t checked_at = 0;
    const uint32_t now = time_ms();

    battery_text_update();
    if (now - checked_at < CHECK_MS)
        return;
    checked_at = now;
    look_for_flight();
    battery_use_t use;
    if (battery_text_take(&use)) {
        const battery_flight_log_t f = {0, use.seconds, use.used, use.lowest, use.resistance, use.last};
        add(&f, use.first, use.landed);
    }

    if (dvr_is_recording && !was_recording)
        recording_since = now;
    was_recording = dvr_is_recording;
    const bool is_next = (was_recording && now - recording_since >= NEXT_MS) || battery_text_is_running(NEXT_MS);
    if (is_next && (!touched_at || now - touched_at >= TOUCHED_MS))
        hidden = true;
    visible = g_setting.record.battery_log && is_asked() && !hidden && (int32_t)(now - ask_at) >= 0;
}

bool battery_log_question(battery_question_t *question) {
    if (!visible || g_app_state != APP_STATE_VIDEO || !is_asked())
        return false;
    const battery_flight_log_t *f = &flights[count - 1];
    *question = (battery_question_t){choice, lroundf(f->used), lroundf(f->seconds)};
    return true;
}

bool battery_log_key(uint8_t key) {
    battery_question_t question;
    if (!battery_log_question(&question))
        return false;
    touched_at = LV_MAX(1, time_ms());
    if (key == DIAL_KEY_UP || key == DIAL_KEY_DOWN) {
        choice = LV_CLAMP(0, choice + (key == DIAL_KEY_UP ? 1 : -1), BATTERY_MOST_NUMBER);
        return true;
    }
    if (key != DIAL_KEY_CLICK)
        return false;
    visible = false;
    if (choice) {
        flights[count - 1].number = choice;
        osd_message(false, "%s %d", _lang("Saved as battery"), choice);
    } else {
        drop(count - 1);
        osd_message(false, "%s", _lang("Not saved"));
    }
    save();
    return true;
}

int battery_log_count(void) {
    return count;
}

const battery_flight_log_t *battery_log_get(int index) {
    return &flights[index];
}

void battery_log_set_number(int index, int number) {
    flights[index].number = number;
    save();
}

void battery_log_remove(int index) {
    drop(index);
    save();
}

void battery_log_remove_number(int number) {
    for (int i = count - 1; i >= 0; i--)
        if (LV_MAX(0, flights[i].number) == number)
            drop(i);
    save();
}

int battery_log_numbers(int *numbers) {
    bool known[BATTERY_MOST_NUMBER + 1] = {0};
    int found = 0;
    for (int i = 0; i < count; i++)
        known[LV_MAX(0, flights[i].number)] = true;
    for (int n = 1; n <= BATTERY_MOST_NUMBER; n++)
        if (known[n])
            numbers[found++] = n;
    if (known[0])
        numbers[found++] = 0;
    return found;
}

int battery_log_flights(int number, int *indexes) {
    int found = 0;
    for (int i = 0; i < count; i++)
        if (LV_MAX(0, flights[i].number) == number)
            indexes[found++] = i;
    return found;
}

battery_summary_t battery_log_summary(int number) {
    int indexes[BATTERY_MOST_FLIGHTS], measured = 0;
    battery_summary_t s = {.flights = battery_log_flights(number, indexes), .lowest = 99};
    float early = 0, late = 0;

    for (int i = s.flights - 1; i >= 0; i--) {
        const battery_flight_log_t *f = &flights[indexes[i]];
        s.used += f->used / s.flights;
        s.lowest = fminf(s.lowest, f->lowest);
        if (f->resistance > 0 && measured++ < RECENT)
            late += f->resistance;
    }
    if (measured)
        s.resistance = late / LV_MIN(measured, RECENT);
    for (int i = 0, n = 0; i < s.flights && n < RECENT; i++)
        if (flights[indexes[i]].resistance > 0)
            early += flights[indexes[i]].resistance / RECENT, n++;
    s.worse = number && measured >= 2 * RECENT && s.resistance > early * WORSE && s.resistance > early + WORSE_BY;
    return s;
}
