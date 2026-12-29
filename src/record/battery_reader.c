#include "battery_reader.h"

#include <pthread.h>
#include <sched.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <log/log.h>
#include <media/mpi_vi.h>

#include "battery_flight.h"
#include "osd_digits.h"
#include "record_definitions.h"

// The library does not lock its channel numbers: two threads that look for a free one can get the
// same, and then the recorder never stops. The others count up from 0, so take the last one.
#define CHANNEL    3
#define DELAY_MS   3000 // after the preview picture
#define NO_PICTURE 100  // tries, 20 ms or more each
#define PERIOD_MS  250
#define MOST       (4 * 3600) // readings, one hour
#define PLACE_FILE "/mnt/UDISK/osd_place" // of the numbers, stays after a restart

static pthread_t thread;
static bool running = false;
static volatile bool stopping = false;
static VI_DEV vi_dev;

// The numbers are read in their own thread, so that no picture has to wait
static uint8_t picture[OSD_WIDTH * OSD_HEIGHT];
static bool is_pal, is_narrow;
static float cut_time;
static battery_sample_t samples[MOST];
static int sample_count, longest_ms;
static bool cut_waiting, cut_last;
static pthread_mutex_t cut_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cut_changed = PTHREAD_COND_INITIALIZER;

static int64_t clock_us(clockid_t clock) {
    struct timespec t;
    clock_gettime(clock, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

typedef enum {
    CUT_NONE, // no picture
    CUT_SKIPPED,
    CUT_READY
} cut_t;

static cut_t get_cut(bool wanted, int *error) {
    VIDEO_FRAME_INFO_S frame;
    cut_t result = CUT_SKIPPED;

    memset(&frame, 0, sizeof(frame));
    *error = AW_MPI_VI_GetFrame(vi_dev, CHANNEL, &frame, 500);
    if (*error != SUCCESS) {
        usleep(20000);
        return CUT_NONE;
    }
    const VIDEO_FRAME_S *f = &frame.VFrame;
    if (wanted && f->mpVirAddr[0] && f->mWidth == OSD_WIDTH && f->mHeight >= OSD_HEIGHT) {
        // mStride is the size of the whole picture here, the rows have no gaps
        for (int y = 0; y < OSD_HEIGHT; y++)
            if (osd_digits_needs(y))
                memcpy(&picture[y * OSD_WIDTH], (const uint8_t *)f->mpVirAddr[0] + y * OSD_WIDTH, OSD_WIDTH);
        result = CUT_READY;
    }
    AW_MPI_VI_ReleaseFrame(vi_dev, CHANNEL, &frame);
    return result;
}

static void *numbers_thread(void *arg) {
    // only gets the time that nothing else needs
    pthread_setschedparam(pthread_self(), SCHED_IDLE, &(struct sched_param){0});
    pthread_mutex_lock(&cut_mutex);
    for (;;) {
        while (!cut_waiting && !cut_last)
            pthread_cond_wait(&cut_changed, &cut_mutex);
        if (cut_last)
            break;
        pthread_mutex_unlock(&cut_mutex);
        const int64_t start = clock_us(CLOCK_THREAD_CPUTIME_ID);
        const osd_numbers_t n = osd_digits_read(picture);
        const int ms = (clock_us(CLOCK_THREAD_CPUTIME_ID) - start) / 1000;
        longest_ms = ms > longest_ms ? ms : longest_ms;
        if (sample_count < MOST)
            samples[sample_count++] = (battery_sample_t){cut_time, n.volts, n.amps, n.mah};
        pthread_mutex_lock(&cut_mutex);
        cut_waiting = false;
    }
    pthread_mutex_unlock(&cut_mutex);
    return NULL;
}

static void take_pictures(void) {
    const int64_t start = clock_us(CLOCK_MONOTONIC);
    int64_t next = start;
    int missing = 0, error = SUCCESS;

    // every picture is taken and given back, else the recorder runs out of them
    while (!stopping && missing < NO_PICTURE) {
        const int64_t now = clock_us(CLOCK_MONOTONIC);
        // does not wait for the other thread, that one may have to wait for long
        bool wanted = now >= next && !pthread_mutex_trylock(&cut_mutex);
        if (wanted) {
            wanted = !cut_waiting;
            pthread_mutex_unlock(&cut_mutex);
        }
        const cut_t got = get_cut(wanted, &error);
        missing = got == CUT_NONE ? missing + 1 : 0;
        if (got != CUT_READY)
            continue;
        next = now + PERIOD_MS * 1000;
        pthread_mutex_lock(&cut_mutex);
        cut_time = (now - start) / 1e6;
        cut_waiting = true;
        pthread_cond_signal(&cut_changed);
        pthread_mutex_unlock(&cut_mutex);
    }
    if (missing)
        LOGE("battery: no picture, %x", error);
}

static bool load_place(osd_place_t *p) {
    FILE *file = fopen(PLACE_FILE, "r");
    if (!file)
        return false;
    const bool ok = fscanf(file, "%d,%d,%d,%d,%d,%d,%d,%d,%d", &p->pal, &p->narrow, &p->font, &p->volts_x, &p->volts_y, &p->amps_x, &p->amps_y, &p->mah_x, &p->mah_y) == 9;
    fclose(file);
    return ok;
}

static void save_place(void) {
    osd_place_t old, p;
    if (!osd_digits_place(&p) || (load_place(&old) && !memcmp(&old, &p, sizeof(p))))
        return;
    FILE *file = fopen(PLACE_FILE, "w");
    if (!file)
        return;
    fprintf(file, "%d,%d,%d,%d,%d,%d,%d,%d,%d\n", p.pal, p.narrow, p.font, p.volts_x, p.volts_y, p.amps_x, p.amps_y, p.mah_x, p.mah_y);
    fclose(file);
    LOGE("battery: font %d, volts at %d,%d, amps at %d,%d, mAh at %d,%d", p.font, p.volts_x, p.volts_y, p.amps_x, p.amps_y, p.mah_x, p.mah_y);
}

static void save_use(void) {
    battery_use_t u;
    if (!battery_use(samples, sample_count, &u)) {
        LOGE("battery: %d readings, not flown", sample_count);
        return;
    }
    FILE *file = fopen(BATTERY_USE_FILE ".new", "w");
    if (!file)
        return;
    fprintf(file, BATTERY_USE_FORMAT "\n", u.seconds, u.used, u.lowest, u.resistance, u.first, u.last, u.landed);
    fclose(file);
    rename(BATTERY_USE_FILE ".new", BATTERY_USE_FILE);
    LOGE("battery: %d readings, %.0f mAh, longest %d ms", sample_count, u.used, longest_ms);
}

static void *reader_thread(void *arg) {
    pthread_t numbers;

    for (int waited = 0; waited < DELAY_MS && !stopping; waited += 50)
        usleep(50000);
    if (stopping)
        return NULL;

    cut_waiting = cut_last = false;
    sample_count = 0;
    osd_place_t place;
    osd_digits_start(is_pal, is_narrow, load_place(&place) ? &place : NULL);
    longest_ms = 0;
    if (pthread_create(&numbers, NULL, numbers_thread, NULL))
        return NULL;
    int error = AW_MPI_VI_CreateVirChn(vi_dev, CHANNEL, NULL);
    if (error == SUCCESS) {
        error = AW_MPI_VI_EnableVirChn(vi_dev, CHANNEL);
        if (error == SUCCESS) {
            take_pictures();
            AW_MPI_VI_DisableVirChn(vi_dev, CHANNEL);
        }
        AW_MPI_VI_DestoryVirChn(vi_dev, CHANNEL);
    }
    if (error != SUCCESS)
        LOGE("battery: no channel, %x", error);
    pthread_mutex_lock(&cut_mutex);
    cut_last = true;
    pthread_cond_signal(&cut_changed);
    pthread_mutex_unlock(&cut_mutex);
    pthread_join(numbers, NULL);
    save_place();
    save_use();
    return NULL;
}

void battery_reader_start(VI_DEV dev, bool pal, bool narrow) {
    if (running)
        return;
    is_pal = pal;
    is_narrow = narrow;
    vi_dev = dev;
    stopping = false;
    running = !pthread_create(&thread, NULL, reader_thread, NULL);
}

void battery_reader_stop(void) {
    if (!running)
        return;
    stopping = true;
    osd_digits_cancel();
    pthread_join(thread, NULL);
    running = false;
}
