#include "core/source.h"

#include "core/app_state.h"
#include "core/common.hh"
#include "core/dvr.h"
#include "core/osd.h"
#include "core/settings.h"
#include "driver/beep.h"
#include "lang/language.h"
#include "ui/page_common.h"

bool source_has_tuner(void) {
#if defined(HDZGOGGLE)
    return false;
#elif defined(HDZGOGGLE2)
    return g_setting.source.analog_module == SETTING_SOURCES_ANALOG_MODULE_INTERNAL;
#else
    return true;
#endif
}

static void select_hdzero() {
    app_switch_to_hdzero(true);
    app_state_push(APP_STATE_VIDEO);
    g_source_info.source = SOURCE_HDZERO;
    dvr_select_audio_source(g_setting.record.audio_source);
    dvr_enable_line_out(true);
}

static void select_hdmi() {
    if (g_source_info.hdmi_in_status)
        app_switch_to_hdmi_in();
}

static void select_av_in() {
    app_switch_to_analog(1);
    app_state_push(APP_STATE_VIDEO);
    g_source_info.source = SOURCE_AV_IN;
    dvr_select_audio_source(g_setting.record.audio_source);
    dvr_enable_line_out(true);
}

static void select_analog() {
    app_switch_to_analog(0);
    app_state_push(APP_STATE_VIDEO);
    g_source_info.source = SOURCE_AV_MODULE;
    dvr_select_audio_source(g_setting.record.audio_source);
    dvr_enable_line_out(true);
}

void source_open(source_t source) {
    switch (source) {
    case SOURCE_HDZERO:
        select_hdzero();
        break;
    case SOURCE_AV_MODULE:
        select_analog();
        break;
    case SOURCE_AV_IN:
        select_av_in();
        break;
    case SOURCE_HDMI_IN:
        app_switch_to_hdmi_in();
        break;
    }
}

static void source_message() {
    switch (g_source_info.source) {
    case SOURCE_HDZERO:
        osd_message(false, "HDZero %s", channel2str(1, g_setting.source.hdzero_band, g_setting.scan.channel & 0x7F));
        break;
    case SOURCE_AV_MODULE:
        osd_message(false, "%s %s", _lang("Analog"), source_has_tuner() ? channel2str(0, 0, g_setting.source.analog_channel) : "");
        break;
    case SOURCE_AV_IN:
        osd_message(false, "AV %s", _lang("In"));
        break;
    case SOURCE_HDMI_IN:
        osd_message(false, "HDMI %s", _lang("In"));
        break;
    }
}

void source_toggle() {
    beep_dur(BEEP_SHORT);
    switch (g_source_info.source) {
    case SOURCE_HDZERO:
        select_analog();
        break;
    case SOURCE_AV_MODULE:
        select_hdzero();
        break;
    case SOURCE_AV_IN:
        select_hdzero();
        break;
    case SOURCE_HDMI_IN:
        select_hdzero();
        break;
    }
    source_message();
}

void source_cycle() {
    beep_dur(BEEP_SHORT);
    switch (g_source_info.source) {
    case SOURCE_HDZERO:
        if (g_source_info.hdmi_in_status) {
            select_hdmi();
        } else {
            select_av_in();
        }
        break;
    case SOURCE_AV_MODULE:
        select_hdzero();
        break;
    case SOURCE_AV_IN:
        select_analog();
        break;
    case SOURCE_HDMI_IN:
        select_av_in();
        break;
    }
    source_message();
}
