#include "core/osd_file.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <log/log.h>

#include "core/battery.h"
#include "core/common.hh"
#include "core/dvr.h"
#include "core/msp_displayport.h"
#include "core/settings.h"
#include "record/record_definitions.h"
#include "ui/page_common.h"
#include "util/time.h"

// The files that the Walksnail OSD tools read
#define GRID_W   53
#define GRID_H   20
#define OFFSET_X ((GRID_W - HD_HMAX) / 2)
#define OFFSET_Y ((GRID_H - HD_VMAX) / 2)

#define CHECK_MS 50
#define KEEP_MS  1000 // a frame is written at least this often

typedef struct {
    char variant[4];
    uint8_t unused[32];
    uint16_t width, height;
} osd_header_t;

typedef struct {
    uint32_t ms;
    uint16_t text[GRID_H][GRID_W];
} osd_frame_t;

static FILE *osd, *srt;
static struct stat video; // of NOW_RECORDING_FILE, it's written again for every video
static uint32_t started_at, written_at, srt_count;
static uint16_t written[HD_VMAX][HD_HMAX];

static bool write_header(void) {
    osd_header_t header = {.width = GRID_W, .height = GRID_H};
    memcpy(header.variant, fc_variant, sizeof(header.variant));
    return fwrite(&header, sizeof(header), 1, osd) == 1;
}

static bool write_osd(uint32_t now) {
    osd_frame_t frame = {.ms = now};
    memcpy(written, fc_osd, sizeof(written));
    for (int y = 0; y < HD_VMAX; y++)
        memcpy(&frame.text[y + OFFSET_Y][OFFSET_X], written[y], sizeof(written[y]));
    written_at = now;
    return fwrite(&frame, sizeof(frame), 1, osd) == 1 && fflush(osd) == 0;
}

static void write_srt_time(uint32_t s, const char *end) {
    fprintf(srt, "%02u:%02u:%02u,000%s", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60), end);
}

// The tools need every value, the ones HDZero doesn't have are 0
static bool write_srt(void) {
    const uint32_t s = srt_count++;
    const int mv = battery_get_millivolts(false);
    fprintf(srt, "%u\n", (unsigned)srt_count);
    write_srt_time(s, " --> ");
    write_srt_time(s + 1, "\n");
    fprintf(srt, "Signal:%u CH:%u FlightTime:%u SBat:0.0V GBat:%d.%dV Delay:0ms Bitrate:0.0Mbps Distance:0m\n\n",
            link_quality, g_setting.scan.channel & 0x7f, (unsigned)s, mv / 1000, mv / 100 % 10);
    return fflush(srt) == 0;
}

static void close_files(void) {
    if (osd) {
        write_osd(time_ms() - started_at);
        if (fseek(osd, 0, SEEK_SET) == 0) // the drone can connect after the start
            write_header();
        fclose(osd);
    }
    if (srt)
        fclose(srt);
    osd = srt = NULL;
}

static FILE *open_file(const char *name, const char *ext) {
    char path[512];
    const char *dot = strrchr(name, '.');
    if (!dot)
        return NULL;
    snprintf(path, sizeof(path), "%.*s.%s", (int)(dot - name), name, ext);
    FILE *file = fopen(path, "wb");
    if (!file)
        LOGE("can't open %s", path);
    return file;
}

static bool open_files(void) {
    char name[256] = "";
    struct timespec now;
    FILE *file = fopen(NOW_RECORDING_FILE, "r");
    if (!file)
        return false;
    clock_gettime(CLOCK_REALTIME, &now);
    const bool ok = fstat(fileno(file), &video) == 0 && fgets(name, sizeof(name), file);
    fclose(file);
    if (!ok)
        return false;

    const int64_t age = (now.tv_sec - video.st_mtim.tv_sec) * 1000LL + (now.tv_nsec - video.st_mtim.tv_nsec) / 1000000;
    started_at = time_ms() - (age > 0 ? age : 0);
    srt_count = 0;
    osd = open_file(name, REC_packOSD);
    srt = open_file(name, REC_packSRT);
    return osd && srt && write_header() && write_osd(0) && write_srt();
}

static bool is_same_video(void) {
    struct stat st;
    return stat(NOW_RECORDING_FILE, &st) == 0 && st.st_ino == video.st_ino &&
           st.st_mtim.tv_sec == video.st_mtim.tv_sec && st.st_mtim.tv_nsec == video.st_mtim.tv_nsec;
}

static bool update_files(void) {
    const uint32_t now = time_ms() - started_at;
    bool ok = true;
    if (now - written_at >= KEEP_MS || memcmp(written, fc_osd, sizeof(written)) != 0)
        ok = write_osd(now);
    while (ok && now >= srt_count * 1000)
        ok = write_srt();
    return ok;
}

void *thread_osd_file(void *ptr) {
    bool failed = false; // not again for the same video
    for (;; usleep(CHECK_MS * 1000)) {
        const bool wanted = dvr_is_recording && g_setting.record.osd_file && g_source_info.source == SOURCE_HDZERO;
        if ((osd || failed) && (!wanted || !is_same_video())) {
            close_files();
            failed = false;
        }
        if (!wanted || failed || access(NOW_RECORDING_FILE, F_OK) != 0)
            continue;
        if (!(osd ? update_files() : open_files())) {
            LOGE("can't write the osd files");
            close_files();
            failed = true;
        }
    }
    return NULL;
}
