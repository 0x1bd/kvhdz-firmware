#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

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
bool video_file_delete_oldest(bool dates_are_newer);

int get_videofile_cnt();
bool videofiles_none_found();
void clear_videofile_cnt();

#ifdef __cplusplus
}
#endif
