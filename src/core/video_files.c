#include "core/video_files.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <log/log.h>

#include "util/filesystem.h"
#include "util/system.h"

media_db_t media_db;
static bool none_found = false;

bool videofiles_none_found() {
    return none_found;
}

int get_videofile_cnt() {
    return media_db.count;
}

void clear_videofile_cnt() {
    media_db.count = 0;
    media_db.cur_sel = 0;
}

media_file_node_t *video_file_get(int seq) {
    int seq_reserve = media_db.count - 1 - seq;
    return &media_db.list[seq_reserve];
}

static int hot_alphasort(const struct dirent **a, const struct dirent **b) {
    const bool a_hot = strncmp((*a)->d_name, REC_hotPREFIX, 4) == 0;
    const bool b_hot = strncmp((*b)->d_name, REC_hotPREFIX, 4) == 0;
    if (a_hot && !b_hot) {
        return -1;
    }
    if (!a_hot && b_hot) {
        return 1;
    }
    return strcoll((*a)->d_name, (*b)->d_name);
}

static bool dvr_has_stars(const char *filename) {
    char star_file[256] = "";
    int count = snprintf(star_file, sizeof(star_file), "%s" REC_starSUFFIX, filename);

    return fs_file_exists(star_file);
}

int walk_sdcard() {
    char fname[512];

    media_db.count = 0;
    media_db.cur_sel = 0;

    struct dirent **namelist;
    int count = scandir(MEDIA_FILES_DIR, &namelist, NULL, hot_alphasort);
    none_found = true;
    if (count == -1) {
        return 0;
    }

    for (size_t i = 0; i < count; i++) {
        struct dirent *in_file = namelist[i];
        if (in_file->d_name[0] == '.') {
            continue;
        }

        const char *dot = strrchr(in_file->d_name, '.');
        if (dot == NULL) {
            // '.' not found
            continue;
        }

        if (strcasecmp(dot, "." REC_packTS) != 0 && strcasecmp(dot, "." REC_packMP4) != 0) {
            continue;
        }

        snprintf(fname, sizeof(fname), "%s%s", MEDIA_FILES_DIR, in_file->d_name);

        long size = fs_filesize(fname);
        size >>= 20; // in MB
        if (size < 5) {
            // skip small files
            continue;
        }

        if (media_db.count >= MAX_VIDEO_FILES) {
            LOGI("max video file cnt reached %d,skipped", MAX_VIDEO_FILES);
            continue;
        }

        media_file_node_t *pnode = &media_db.list[media_db.count];
        ZeroMemory(pnode->filename, sizeof(pnode->filename));
        ZeroMemory(pnode->label, sizeof(pnode->label));
        ZeroMemory(pnode->ext, sizeof(pnode->ext));
        strcpy(pnode->filename, in_file->d_name);
        strncpy(pnode->label, in_file->d_name, dot - in_file->d_name);
        strcpy(pnode->ext, dot + 1);
        pnode->star = dvr_has_stars(fname);

        pnode->size = size;

        LOGI("%d: %s-%dMB", media_db.count, pnode->filename, size);

        media_db.count++;
        none_found = false;
    }

    for (size_t i = 0; i < count; i++) {
        free(namelist[i]);
    }
    free(namelist);

    return media_db.count;
}

static int find_next_available_hot_index() {
    DIR *fd = opendir(MEDIA_FILES_DIR);
    if (!fd) {
        return 1;
    }

    int result = 0;
    struct dirent *in_file;
    while ((in_file = readdir(fd))) {
        if (in_file->d_name[0] == '.' || strncmp(in_file->d_name, REC_hotPREFIX, 4) != 0) {
            continue;
        }

        const char *dot = strrchr(in_file->d_name, '.');
        if (dot == NULL) {
            // '.' not found
            continue;
        }

        if (strcasecmp(dot, "." REC_packTS) != 0 && strcasecmp(dot, "." REC_packMP4) != 0) {
            continue;
        }

        int index = 0;
        if (sscanf(in_file->d_name, REC_packHotPREFIX "%d", &index) != 1) {
            continue;
        }

        if (index > result) {
            result = index;
        }
    }
    closedir(fd);

    return result + 1;
}

bool video_file_mark(int seq) {
    media_file_node_t const *const pnode = video_file_get(seq);
    if (!pnode) {
        return false;
    }
    if (strncmp(pnode->filename, REC_hotPREFIX, 4) == 0) {
        // file already marked hot
        return false;
    }

    const int index = find_next_available_hot_index();

    char cmd[256];
    char newLabel[68];
    snprintf(newLabel, sizeof(newLabel), "%s%s", REC_hotPREFIX, pnode->label);

    snprintf(cmd, sizeof(cmd), "mv %s%s %s%s.%s", MEDIA_FILES_DIR, pnode->filename, MEDIA_FILES_DIR, newLabel, pnode->ext);
    system_exec(cmd);
    snprintf(cmd, sizeof(cmd), "mv %s%s." REC_packJPG " %s%s." REC_packJPG, MEDIA_FILES_DIR, pnode->label, MEDIA_FILES_DIR, newLabel);
    system_exec(cmd);
    snprintf(cmd, sizeof(cmd), "mv %s%s" REC_starSUFFIX " %s%s.%s" REC_starSUFFIX, MEDIA_FILES_DIR, pnode->filename, MEDIA_FILES_DIR, newLabel, pnode->ext);
    system_exec(cmd);

    walk_sdcard();
    return true;
}

bool video_file_delete(int seq) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "rm %s%s.*", MEDIA_FILES_DIR, video_file_get(seq)->label);
    if (system_exec(cmd) == -1)
        return false;
    walk_sdcard();
    return true;
}
