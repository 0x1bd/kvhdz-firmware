#include "dvr.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <log/log.h>
#include <minIni.h>

#include "../conf/targets.h"

#include "core/msp_displayport.h"
#include "core/osd.h"
#include "core/settings.h"
#include "core/video_files.h"
#include "driver/hardware.h"
#include "lang/language.h"
#include "record/record_definitions.h"
#include "ui/page_common.h"
#include "util/sdcard.h"
#include "util/system.h"
#include "util/time.h"

bool dvr_is_recording = false;
bool record_pending = false;
bool dvr_stopped_by_hand = false;

static volatile bool is_stopping = false;
static pthread_mutex_t dvr_mutex;

#define ROOM_LOW  300 // MB
#define ROOM_WANT 1000

static void make_room() {
    static uint32_t last_try = 0;
    if (!g_setting.record.replace_oldest)
        return;
    sdcard_update_free_size();
    if (sdcard_free_size() >= ROOM_LOW || (last_try && time_ms() - last_try < 2000))
        return;
    last_try = time_ms();
    while (sdcard_free_size() < ROOM_WANT && video_file_delete_oldest(g_setting.record.naming == SETTING_NAMING_DATE))
        sdcard_update_free_size();
}

bool dvr_has_room() {
    pthread_mutex_lock(&dvr_mutex);
    make_room();
    pthread_mutex_unlock(&dvr_mutex);
    return !sdcard_is_full();
}

// The recorder keeps its pid file locked while it runs
static bool recorder_is_running() {
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    const int fd = open(LOCKFILE, O_RDWR);
    if (fd < 0)
        return false;
    const bool running = fcntl(fd, F_GETLK, &lock) == 0 && lock.l_type != F_UNLCK;
    close(fd);
    return running;
}

///////////////////////////////////////////////////////////////////
//-1=error;
// 0=idle,1=recording,2=stopped,3=No SD card,4=recorf file path error,
// 5=SD card Full,6=Encoder error,7=Open Record File Failed
void dvr_update_status() {
    pthread_mutex_lock(&dvr_mutex);
    if (dvr_is_recording && !is_stopping) {
        int ret = -1;
        FILE *fp = fopen("/tmp/record.dat", "r");
        if (fp) {
            fscanf(fp, "%d", &ret);
            fclose(fp);
        }
        if (!recorder_is_running()) {
            LOGE("the recorder has stopped, starting it again");
            ret = -1;
            system_exec(REC_PROCESS " > /dev/null 2>&1 &");
            sleep(1);
        }
        if (ret != 1) {
            dvr_is_recording = false;
            system_script(REC_STOP);
            record_pending = false;
            osd_message(true, "%s", _lang(ret == 5 ? "SD card full" : "Recording failed"));
            sleep(2);                         // wait for record process
        } else {
            make_room();
        }
    }
    pthread_mutex_unlock(&dvr_mutex);
}

void dvr_enable_line_out(bool enable) {
    char buf[128];
    if (enable) {
        snprintf(buf, sizeof(buf), "%s out_on", AUDIO_SEL_SH);
        system_exec(buf);
        snprintf(buf, sizeof(buf), "%s out_linein_on", AUDIO_SEL_SH);
        system_exec(buf);
        snprintf(buf, sizeof(buf), "%s out_dac_off", AUDIO_SEL_SH);
        system_exec(buf);
    } else {
        snprintf(buf, sizeof(buf), "%s out_off", AUDIO_SEL_SH);
        system_exec(buf);
    }
}

void dvr_select_audio_source(uint8_t source) {
    char buf[128];
    char *audio_source[3] = {
        "in_mic1",
        "in_mic2",
        "in_linein"};

    if (source > 2)
        source = 2;
    snprintf(buf, sizeof(buf), "%s %s", AUDIO_SEL_SH, audio_source[source]);
    system_exec(buf);
}

// video input config
void dvr_update_vi_conf(video_resolution_t fmt) {
    pthread_mutex_lock(&dvr_mutex);
    switch (fmt) {
    case VR_720P50:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 50, REC_CONF);
        break;
    case VR_720P60:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 60, REC_CONF);
        break;
    case VR_720P30:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 30, REC_CONF);
        break;
    case VR_540P90:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 90, REC_CONF);
        break;
    case VR_540P60:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 60, REC_CONF);
        break;
    case VR_960x720P60:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 60, REC_CONF);
        break;
    case VR_540P90_CROP:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 90, REC_CONF);
        break;
#if defined(HDZGOGGLE) || defined(HDZGOGGLE2)
    case VR_1080P30:
        ini_putl("vi", "width", 1920, REC_CONF);
        ini_putl("vi", "height", 1080, REC_CONF);
        ini_putl("vi", "fps", 30, REC_CONF);
        break;
    case VR_1080P24:
        ini_putl("vi", "width", 1920, REC_CONF);
        ini_putl("vi", "height", 1080, REC_CONF);
        ini_putl("vi", "fps", 50, REC_CONF);
        break;
    case VR_1080P50:
        ini_putl("vi", "width", 1920, REC_CONF);
        ini_putl("vi", "height", 1080, REC_CONF);
        ini_putl("vi", "fps", 50, REC_CONF);
        break;
    case VR_1080P60:
        ini_putl("vi", "width", 1920, REC_CONF);
        ini_putl("vi", "height", 1080, REC_CONF);
        ini_putl("vi", "fps", 59, REC_CONF); // If set fps to 60, DVR is wrong. I don't know why. 59 or 61 is ok.
        break;
#elif defined HDZBOXPRO
    case VR_1080P30:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 60, REC_CONF);
        break;
    case VR_1080P24:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 50, REC_CONF);
        break;
    case VR_1080P50:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 50, REC_CONF);
        break;
    case VR_1080P60:
        ini_putl("vi", "width", 1280, REC_CONF);
        ini_putl("vi", "height", 720, REC_CONF);
        ini_putl("vi", "fps", 59, REC_CONF); // If set fps to 60, DVR is wrong. I don't know why. 59 or 61 is ok.
        break;
#endif
    }
    pthread_mutex_unlock(&dvr_mutex);
    sync();

    LOGI("update_record_vi_conf: fmt=%d", fmt);
}

static void *toggle_thread(void *arg) {
    dvr_cmd(DVR_TOGGLE);
    return NULL;
}

// Takes seconds, the button must not hold up the screen for so long
void dvr_toggle() {
    pthread_t thread;
    if (pthread_create(&thread, NULL, toggle_thread, NULL) == 0)
        pthread_detach(thread);
}

static void *stop_thread(void *arg) {
    dvr_cmd(DVR_STOP);
    is_stopping = false;
    return NULL;
}

// Doesn't wait for the recorder, so changing the channel doesn't take seconds
void dvr_stop() {
    if (is_stopping)
        return;

    pthread_t thread;
    is_stopping = true;
    if (pthread_create(&thread, NULL, stop_thread, NULL) == 0)
        pthread_detach(thread);
    else
        stop_thread(NULL);
}

void dvr_star() {
    pthread_mutex_lock(&dvr_mutex);
    if (dvr_is_recording) {
        char current_dvr_file[256] = "";
        FILE *now_recording_file = fopen(NOW_RECORDING_FILE, "r");
        if (now_recording_file) {
            const size_t read_count = fread(current_dvr_file, 1, sizeof(current_dvr_file) - 1, now_recording_file);
            struct stat info;
            if (read_count > 0 && ferror(now_recording_file) == 0 && fstat(fileno(now_recording_file), &info) == 0) {
                current_dvr_file[read_count] = '\0';
                strcat(current_dvr_file, REC_starSUFFIX);
                FILE *like_file = fopen(current_dvr_file, "a");
                if (like_file) {
                    // The recorder writes this file again for every new video
                    unsigned recording_duration_s = time(NULL) - info.st_mtime;
                    unsigned minutes = recording_duration_s / 60;
                    unsigned seconds = recording_duration_s % 60;
                    fprintf(like_file, REC_starFORMAT, minutes, seconds);
                    fclose(like_file);
                    osd_message(false, "%s %02u:%02u", _lang("Marked at"), minutes, seconds);
                }
            }
            fclose(now_recording_file);
        }
    } else {
        osd_message(true, "%s", _lang("Not recording"));
    }
    pthread_mutex_unlock(&dvr_mutex);
}

static void dvr_update_record_conf() {
    int bitrate_scale;
    switch (g_setting.record.bitrate_scale) {
    case SETTING_RECORD_BITRATE_SCALE_NORMAL:
        bitrate_scale = 1;
        break;
    case SETTING_RECORD_BITRATE_SCALE_HALF:
        bitrate_scale = 2;
        break;
    case SETTING_RECORD_BITRATE_SCALE_QUARTER:
        bitrate_scale = 4;
        break;
    default:
        bitrate_scale = 1;
        break;
    }
    if (g_setting.record.format_ts)
        ini_puts("record", "type", "ts", REC_CONF);
    else
        ini_puts("record", "type", "mp4", REC_CONF);

    if (g_source_info.source == SOURCE_HDZERO) {
        LOGI("CAM_MODE=%d", CAM_MODE);
        if (CAM_MODE == VR_1080P30 || CAM_MODE == VR_1080P24) {
            ini_putl("venc", "width", 1920, REC_CONF);
            ini_putl("venc", "height", 1080, REC_CONF);
        } else {
            ini_putl("venc", "width", 1280, REC_CONF);
            ini_putl("venc", "height", 720, REC_CONF);
        }

        if (CAM_MODE == VR_1080P30) { // 1080p30
            ini_putl("venc", "fps", 60, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
        } else if (CAM_MODE == VR_1080P24) { // 1080p24
            ini_putl("venc", "fps", 50, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
        } else if (CAM_MODE == VR_540P90 || CAM_MODE == VR_540P90_CROP) { // 90fps
            ini_putl("venc", "fps", 90, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
        } else {
            ini_putl("venc", "fps", 60, REC_CONF);
            ini_putl("venc", "kbps", 24000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 1, REC_CONF);
        }
    } else if (g_source_info.source == SOURCE_AV_IN || g_source_info.source == SOURCE_AV_MODULE) { // Analog
        ini_putl("venc", "width", 1280, REC_CONF);
        ini_putl("venc", "height", 720, REC_CONF);

        ini_putl("venc", "kbps", 24000 / bitrate_scale, REC_CONF);
        ini_putl("venc", "h265", 1, REC_CONF);
        if (g_hw_stat.av_pal[g_hw_stat.is_av_in])
            ini_putl("venc", "fps", 50, REC_CONF);
        else
            ini_putl("venc", "fps", 60, REC_CONF);
    } else if (g_source_info.source == SOURCE_HDMI_IN) {
        LOGI("g_hw_stat.hdmiin_vtmg=%d", g_hw_stat.hdmiin_vtmg);
        switch (g_hw_stat.hdmiin_vtmg) {
        case HDMIIN_VTMG_1080P60:
            ini_putl("venc", "width", 1920, REC_CONF);
            ini_putl("venc", "height", 1080, REC_CONF);
            ini_putl("venc", "fps", 60, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        case HDMIIN_VTMG_1080P50:
            ini_putl("venc", "width", 1920, REC_CONF);
            ini_putl("venc", "height", 1080, REC_CONF);
            ini_putl("venc", "fps", 50, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        case HDMIIN_VTMG_1080Pother:
            ini_putl("venc", "width", 1920, REC_CONF);
            ini_putl("venc", "height", 1080, REC_CONF);
            ini_putl("venc", "fps", 50, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        case HDMIIN_VTMG_720P50:
            ini_putl("venc", "width", 1280, REC_CONF);
            ini_putl("venc", "height", 720, REC_CONF);
            ini_putl("venc", "fps", 50, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        case HDMIIN_VTMG_720P60:
            ini_putl("venc", "width", 1280, REC_CONF);
            ini_putl("venc", "height", 720, REC_CONF);
            ini_putl("venc", "fps", 60, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        case HDMIIN_VTMG_720P100:
            ini_putl("venc", "width", 1280, REC_CONF);
            ini_putl("venc", "height", 720, REC_CONF);
            ini_putl("venc", "fps", 90, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        default:
            ini_putl("venc", "width", 1280, REC_CONF);
            ini_putl("venc", "height", 720, REC_CONF);
            ini_putl("venc", "fps", 60, REC_CONF);
            ini_putl("venc", "kbps", 34000 / bitrate_scale, REC_CONF);
            ini_putl("venc", "h265", 0, REC_CONF);
            break;
        }
    }

    ini_putl("record", "audio", g_setting.record.audio, REC_CONF);
    dvr_select_audio_source(g_setting.record.audio_source);
    ini_putl("record", "naming", g_setting.record.naming, REC_CONF);
    const bool is_analog = g_source_info.source == SOURCE_AV_IN || g_source_info.source == SOURCE_AV_MODULE;
    int battery_log = 0;
    if (g_setting.record.battery_log && is_analog)
        battery_log = BATTERY_LOG_ON | (g_hw_stat.av_pal[g_hw_stat.is_av_in] ? BATTERY_LOG_PAL : 0) |
                      (g_setting.source.analog_ratio == SETTING_SOURCES_ANALOG_RATIO_4_3 ? BATTERY_LOG_NARROW : 0);
    ini_putl("record", "battery_log", battery_log, REC_CONF);

    sync();
}

// The recorder deletes this file once the video is closed
static void stop_recorder() {
    const bool has_file = access(NOW_RECORDING_FILE, F_OK) == 0;
    system_script(REC_STOP);
    for (int i = 0; i < 100; i++) { // 2 seconds at most
        if (has_file && access(NOW_RECORDING_FILE, F_OK) != 0)
            break;
        usleep(20 * 1000);
    }
}

// the red dot is enough if it's there
static void tell_recording(const char *text) {
    if (!g_setting.osd.is_visible || !g_setting.osd.element[OSD_GOGGLE_SD_REC].show)
        osd_message(false, "%s", _lang(text));
}

void dvr_cmd(osd_dvr_cmd_t cmd) {
    LOGI("dvr_cmd: sdcard=%d, recording=%d, cmd=%d", g_sdcard_enable, dvr_is_recording, cmd);

    bool start_rec = dvr_is_recording;

    switch (cmd) {
    case DVR_TOGGLE:
        start_rec = !dvr_is_recording && !record_pending;
        break;
    case DVR_STOP:
        start_rec = false;
        break;
    case DVR_START:
        start_rec = true;
        break;
    }

    if (!g_sdcard_enable) {
        record_pending = start_rec;
        if (cmd == DVR_TOGGLE)
            osd_message(true, "%s", _lang("No SD Card"));
        return;
    }

    pthread_mutex_lock(&dvr_mutex);

    if (start_rec) {
        dvr_stopped_by_hand = false;
        if (!dvr_is_recording)
            make_room();
        if (!dvr_is_recording && sdcard_is_full()) {
            osd_message(true, "%s", _lang("SD card full"));
        } else if (!dvr_is_recording) {
            dvr_update_record_conf();
            if (g_sdcard_ready) {
                dvr_is_recording = true;
                record_pending = false;
                tell_recording("Recording started");
                usleep(100 * 1000);
                system_script(REC_START);
                sleep(2); // wait for record process
            } else {
                record_pending = true;
                osd_message(true, "%s", _lang("SD card not ready"));
            }
        }
    } else {
        if (dvr_is_recording) {
            dvr_stopped_by_hand = cmd == DVR_TOGGLE;
            dvr_is_recording = false;
            tell_recording("Recording stopped");
            stop_recorder();
        }
    }

    pthread_mutex_unlock(&dvr_mutex);
}
