#include "media.h"

#include <unistd.h>

#include "adec2ao.h"
#include "awdmx.h"
#include "vdec2vo.h"

typedef struct
{
    Vdec2VoContext_t *vv;
    Adec2AoContext_t *aa;
    AwdmxContext_t *dmx;
    uint32_t state;
    pthread_mutex_t mutex;
    int playingTime; // ms
} PlayContext_t;

static int play_start(PlayContext_t *playCtx) { return -1; }
static int play_pause(PlayContext_t *playCtx) { return -1; }
static int play_stop(PlayContext_t *playCtx) { return -1; }
static int play_seekto(PlayContext_t *playCtx, int seekTime) { return -1; }
static void play_moveStatus(PlayContext_t *playCtx) {}
static void play_onDemuxEof(void *context) {}
void *thread_media(void *params) { return NULL; }

// Plays nothing, but counts the time of a one minute video.
static media_t fake_media;
static volatile uint32_t fake_time;
static volatile bool fake_playing, fake_open;

static void *fake_thread(void *arg) {
    while (fake_open) {
        media_info_t info = {fake_time, 60000};
        if (fake_time >= 60000)
            info.playing_time = -2;
        else if (fake_playing)
            fake_time += 100;
        fake_media.notify(&info);
        usleep(100000);
    }
    return NULL;
}

media_t *media_instantiate(char *filename, notify_cb_t notify) {
    fake_media.notify = notify;
    fake_time = 0;
    fake_playing = false;
    fake_open = true;
    pthread_create(&fake_media.pid, NULL, fake_thread, NULL);
    return &fake_media;
}

void media_control(media_t *media, player_cmd_t *cmd) {
    if (cmd->opt == PLAYER_SEEK)
        fake_time = cmd->params;
    else
        fake_playing = cmd->opt == PLAYER_START;
}

void media_exit(media_t *media) {
    fake_open = false;
    pthread_join(media->pid, NULL);
}

#if HDZGOGGLE
void Display_HDZ(int mode, int is_43) {}
#elif HDZBOXPRO
void Display_720P90(int mode) {}
void Display_720P60_50(int mode, uint8_t is_43) {}
void Display_1080P30(int mode) {}
void Display_1080P24(int mode) {}
#endif
