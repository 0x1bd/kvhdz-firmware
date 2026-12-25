#include "core/video_files.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <log/log.h>

#include "util/filesystem.h"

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

bool video_file_mark(int seq) {
    media_file_node_t const *const pnode = video_file_get(seq);
    if (!pnode) {
        return false;
    }
    if (strncmp(pnode->filename, REC_hotPREFIX, 4) == 0) {
        // file already marked hot
        return false;
    }

    char from[512], to[512];
    char label[VIDEO_NAME_LEN + 8];
    snprintf(label, sizeof(label), "%s%s", REC_hotPREFIX, pnode->label);

    snprintf(from, sizeof(from), "%s%s", MEDIA_FILES_DIR, pnode->filename);
    snprintf(to, sizeof(to), "%s%s.%s", MEDIA_FILES_DIR, label, pnode->ext);
    if (rename(from, to) != 0) {
        LOGE("can't rename %s", from);
        return false;
    }
    snprintf(from, sizeof(from), "%s%s." REC_packJPG, MEDIA_FILES_DIR, pnode->label);
    snprintf(to, sizeof(to), "%s%s." REC_packJPG, MEDIA_FILES_DIR, label);
    rename(from, to);
    snprintf(from, sizeof(from), "%s%s" REC_starSUFFIX, MEDIA_FILES_DIR, pnode->filename);
    snprintf(to, sizeof(to), "%s%s.%s" REC_starSUFFIX, MEDIA_FILES_DIR, label, pnode->ext);
    rename(from, to);

    walk_sdcard();
    return true;
}

// Deletes the video and everything that belongs to it, like the preview
bool video_file_delete(int seq) {
    char prefix[VIDEO_NAME_LEN + 1];
    char path[512];
    struct dirent **files;
    bool ok = true;

    const int len = snprintf(prefix, sizeof(prefix), "%s.", video_file_get(seq)->label);
    const int count = scandir(MEDIA_FILES_DIR, &files, NULL, NULL);
    if (count < 0)
        return false;
    for (int i = 0; i < count; i++) {
        if (strncmp(files[i]->d_name, prefix, len) == 0) {
            snprintf(path, sizeof(path), "%s%s", MEDIA_FILES_DIR, files[i]->d_name);
            if (unlink(path) != 0) {
                LOGE("can't delete %s", path);
                ok = false;
            }
        }
        free(files[i]);
    }
    free(files);

    walk_sdcard();
    return ok;
}
