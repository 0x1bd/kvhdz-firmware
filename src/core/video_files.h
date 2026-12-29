#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "record/record_definitions.h"

#define MEDIA_FILES_DIR REC_diskPATH REC_packPATH
#define MAX_VIDEO_FILES 999

#define VIDEO_NAME_LEN  256

typedef struct {
    char filename[VIDEO_NAME_LEN];
    char label[VIDEO_NAME_LEN];
    char ext[16];
    int size;
    bool star;
} media_file_node_t;

typedef struct {
    media_file_node_t list[MAX_VIDEO_FILES];
    int count;
    int cur_sel;
} media_db_t;

extern media_db_t media_db;

int walk_sdcard();
media_file_node_t *video_file_get(int seq); // newest first
bool video_file_mark(int seq);
bool video_file_delete(int seq);
bool video_files_delete(const bool *wanted); // the list stays as it was until walk_sdcard()
int video_files_delete_percent(void);
#define VIDEO_CUT_SUFFIX "_cut"
typedef enum {
    VIDEO_CUT_OK,
    VIDEO_CUT_FULL,
    VIDEO_CUT_FAILED,
} video_cut_t;
video_cut_t video_file_cut(const char *path, uint32_t start, uint32_t end, uint32_t length, char *label, int len); // ms, takes a while
int video_file_cut_percent(void);
bool video_file_delete_oldest(bool dates_are_newer);

int get_videofile_cnt();
bool videofiles_none_found();
void clear_videofile_cnt();

#ifdef __cplusplus
}
#endif
