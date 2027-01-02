#include "thread.h"

#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#include <log/log.h>

#include "core/app_state.h"
#include "core/battery.h"
#include "core/common.hh"
#include "core/defines.h"
#include "core/dvr.h"
#include "core/fan_control.h"
#include "core/input_device.h"
#include "core/msp_displayport.h"
#include "core/osd.h"
#include "core/osd_file.h"
#include "core/sdcard_tools.h"
#include "core/settings.h"
#include "driver/dm5680.h"
#include "driver/hardware.h"
#include "driver/it66021.h"
#include "driver/nct75.h"
#include "driver/rtc6715.h"
#include "driver/screen.h"
#include "ui/page_common.h"
#include "ui/ui_porting.h"
#include "util/sdcard.h"
#include "util/system.h"

void (*sdcard_ready_cb)() = NULL;

///////////////////////////////////////////////////////////////////////////////
// SD card exist
static void detect_sdcard(void) {
    static bool sdcard_init_scan = true;
    static bool sdcard_enable_last = false;

    bool ok_to_execute =
        sdcard_was_checked() &&
        !sdcard_is_repairing();

    // Only run this logic when page storage repair thread
    // has been invoked at least once and that the sdcard
    // repair is not currently executing.
    if (ok_to_execute) {
        g_sdcard_enable = sdcard_mounted();
        if (!g_sdcard_enable)
            g_sdcard_ready = false;

        // General Runtime behavior
        if (-1 == g_bootup_sdcard_state) {
            g_sdcard_ready = true;
            if ((g_sdcard_enable && !sdcard_enable_last) || g_sdcard_det_req) {
                sdcard_update_free_size();
                g_sdcard_det_req = 0;
                g_sdcard_ready = false;
            }

            // Only repair sd card when inserted
            if (sdcard_init_scan && g_sdcard_enable) {
                if (sdcard_ready_cb) {
                    sdcard_ready_cb();
                    g_sdcard_ready = false;
                }
                sdcard_init_scan = false;
            } else if (!g_sdcard_enable && sdcard_enable_last) {
                g_sdcard_ready = false;
                sdcard_init_scan = true;
            }

            if (record_pending && g_sdcard_ready && dvr_has_room()) {
                dvr_cmd(DVR_START);
            }

            sdcard_enable_last = g_sdcard_enable;
        }
        // SDCard detected at bootup
        else if (1 == g_bootup_sdcard_state) {
            // Wait until card is mounted and ready.
            if (g_sdcard_enable) {
                sdcard_update_free_size();

                // Invoke post bootup completed action
                if (sdcard_ready_cb) {
                    sdcard_ready_cb();
                }

                // Prevent sd repair from re-running twice once
                // we transition into General Runtime behavior!
                sdcard_init_scan = false;
                sdcard_enable_last = true;
                g_bootup_sdcard_state = -1;
                sdcard_ready_cb = sdcard_auto_repair;
            }
        }
        // SDCard NOT found during bootup
        else {
            // Invoke post bootup completed action
            if (sdcard_ready_cb) {
                sdcard_ready_cb();
            }

            g_bootup_sdcard_state = -1;
            sdcard_ready_cb = sdcard_auto_repair;
        }
    }
}

///////////////////////////////////////////////////////////////////////////////
// Signal loss|accquire processing
#define SIGNAL_LOSS_DURATION_THR 20 // 25=4 seconds,
#define SIGNAL_ACCQ_DURATION_THR 10
#define NEXT_FLIGHT_CNT          30 // about 5 seconds without a picture

// After a stop by hand the same flight must not be recorded again
static bool is_same_flight(bool has_picture) {
    static int gone = 0, source, channel;
    const int new_channel = g_source_info.source == SOURCE_HDZERO ? g_setting.scan.channel : g_setting.source.analog_channel;

    if (!dvr_stopped_by_hand) {
        gone = 0;
        source = g_source_info.source;
        channel = new_channel;
        return false;
    }
    gone = has_picture ? 0 : gone + 1;
    if (gone >= NEXT_FLIGHT_CNT || source != g_source_info.source || channel != new_channel || g_app_state != APP_STATE_VIDEO)
        dvr_stopped_by_hand = false;
    return dvr_stopped_by_hand;
}

static void check_source_signal(int vtmg_change) {
    static uint8_t cnt = 0;
    uint8_t is_valid;

    // HDZero digital
    if (g_source_info.source == SOURCE_HDZERO) {
        DM5680_req_rssi();
        DM5680_req_vldflg();
        tune_channel_timer();
    } else if (g_source_info.source == SOURCE_AV_MODULE) {
#if defined(HDZGOGGLE2) || defined(HDZBOXPRO)
        tune_channel_timer();
#endif
    }

    if (g_source_info.source == SOURCE_HDMI_IN)
        is_valid = g_source_info.hdmi_in_status;
    else if (g_source_info.source == SOURCE_AV_IN)
        is_valid = g_source_info.av_in_status;
    else if (g_source_info.source == SOURCE_AV_MODULE)
        is_valid = g_source_info.av_bay_status;
    else
        is_valid = (rx_status[0].rx_valid || rx_status[1].rx_valid);

    if (g_setting.ht.alarm_state == SETTING_HT_ALARM_STATE_VIDEO) {
        g_setting.ht.alarm_on_video = is_valid;
    }

    // Static can look like a signal, but not like a stable picture
    bool has_picture = is_valid;
    if (g_source_info.source == SOURCE_AV_IN || g_source_info.source == SOURCE_AV_MODULE)
        has_picture = is_valid == 2;
    const bool same_flight = is_same_flight(has_picture);

    // exit if no SD card or not in video mode
    if (g_setting.record.mode_manual || (!g_sdcard_enable) || (g_app_state != APP_STATE_VIDEO))
        return;

    // Analog VTMG change -> Restart recording
    if (g_source_info.source >= SOURCE_AV_IN) {
        if (vtmg_change && dvr_is_recording) {
            LOGI("AV VTMG change");
            dvr_cmd(DVR_STOP);
            dvr_cmd(DVR_START);
        }
    }

    // Auto DVT HDZero VTMG change -> stop recording first
    if ((g_source_info.source == SOURCE_HDZERO) && vtmg_change) {
        LOGI("HDZero VTMG change (A)\n");
        dvr_cmd(DVR_STOP);
        system_script(REC_STOP_LIVE);
        cnt = 0;
    }

    // HDMI VTMG change -> Restart recording
    if (g_source_info.source == SOURCE_HDMI_IN && vtmg_change) {
        LOGI("HDMI IN VTMG change");
        dvr_cmd(DVR_STOP);
        cnt = 0;
    }

    if (dvr_is_recording) { // in-recording
        if (!is_valid) {
            cnt++;
            if (cnt >= SIGNAL_LOSS_DURATION_THR) {
                cnt = 0;
                LOGI("Signal lost");
                g_setting.ht.alarm_on_video = false;
                dvr_cmd(DVR_STOP);
            }
        } else
            cnt = 0;
    } else { // not in-recording
        if (is_valid) {
            if (cnt < SIGNAL_ACCQ_DURATION_THR)
                cnt++;
            if (cnt >= SIGNAL_ACCQ_DURATION_THR && has_picture && !same_flight) {
                cnt = 0;
                LOGI("Signal accquired");
                sdcard_update_free_size();
                if (dvr_has_room()) {
                    dvr_cmd(DVR_START);
                }
            }
        } else
            cnt = 0;
    }
}

static void *thread_peripheral(void *ptr) {
    int record_vtmg_change = 0;
    int j = 0, k = 0;

    for (;;) {
        if (j > 50) {
            j = 0;

            fans_auto_ctrl();
            detect_sdcard();
            if (k++ == 4) {
                k = 0;
                battery_update();

#if defined(HDZBOXPRO)
                // note boxpro have only one nct75
                g_temperature.top = nct_read_temperature(NCT_RIGHT);
#elif defined(HDZGOGGLE) || defined(HDZGOGGLE2)
                g_temperature.top = nct_read_temperature(NCT_TOP);
                g_temperature.left = nct_read_temperature(NCT_LEFT) + 100;
                g_temperature.right = nct_read_temperature(NCT_RIGHT);
#endif
                dvr_update_status();
            }
            // detect HDZERO
            record_vtmg_change = HDZERO_detect();

            // detect AV_in/Moudle_bay
            record_vtmg_change |= AV_in_detect();
            g_source_info.av_in_status = g_hw_stat.av_valid[1];
            g_source_info.av_bay_status = g_hw_stat.av_valid[0];

            // detect HDMI in
            record_vtmg_change |= HDMI_in_detect();
            g_source_info.hdmi_in_status = g_hw_stat.hdmiin_valid;

            g_latency_locked = (bool)Get_VideoLatancy_status();
            check_source_signal(record_vtmg_change);
            record_vtmg_change = 0;
        }
        j++;
        usleep(2000);
    }
    return NULL;
}

static void *thread_external_analog_module_power(void *ptr) {
    while (1) {
        external_analog_module_power();
        usleep(10 * 1000);
    }
}

//////////////////////////////////////////////////////////////////////
// local
static threads_obj_t threads_obj;

static void threads_instance(threads_obj_t *obj) {
    int count = 0;
    obj->instance[count++] = thread_peripheral;
    obj->instance[count++] = thread_osd;
    obj->instance[count++] = thread_rtc6715_rssi;
    obj->instance[count++] = thread_external_analog_module_power;
    obj->instance[count++] = thread_osd_file;
    obj->count = count;
}

int create_threads() {
    int ret = 0;
    threads_obj_t *obj = &threads_obj;
    threads_instance(obj);
    for (int i = 0; i < obj->count; i++) {
        ret = pthread_create(&obj->pid[i],
                             NULL,
                             obj->instance[i],
                             NULL);

        if (ret != 0)
            goto thread_create_err;
    }
    return 0;

thread_create_err:
    return -1;
}
