#include "core/video_files.h"

#include <dirent.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

#include <log/log.h>

#include "util/filesystem.h"
#include "util/sdcard.h"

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

#ifndef CARD_ID_FILE
#define CARD_ID_FILE "/sys/block/mmcblk0/device/cid"
#endif

static char listed_card[64];

static void read_card_id(char *id, int len) {
    id[0] = 0;
    FILE *f = fopen(CARD_ID_FILE, "r");
    if (f) {
        fgets(id, len, f);
        fclose(f);
    }
}

// Another card can have a video with the same name
static bool is_listed_card(void) {
    char id[sizeof(listed_card)];
    read_card_id(id, sizeof(id));
    return strcmp(id, listed_card) == 0;
}

static long changed_at(const char *filename) {
    char path[512];
    struct stat st;
    snprintf(path, sizeof(path), "%s%s", MEDIA_FILES_DIR, filename);
    return stat(path, &st) == 0 ? st.st_mtime : 0;
}

int walk_sdcard() {
    char fname[512];

    media_db.count = 0;
    media_db.cur_sel = 0;
    read_card_id(listed_card, sizeof(listed_card));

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
        if (size < 5 && !strstr(in_file->d_name, VIDEO_CUT_SUFFIX)) {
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

static bool is_video(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot && (strcasecmp(dot, "." REC_packTS) == 0 || strcasecmp(dot, "." REC_packMP4) == 0);
}

// Another video with the same label but a different type counts too
static bool label_is_used(const char *label, const char *except) {
    const int len = strlen(label);
    bool used = false;
    DIR *dir = opendir(MEDIA_FILES_DIR);
    if (!dir)
        return false;
    for (struct dirent *file; !used && (file = readdir(dir));)
        used = strncmp(file->d_name, label, len) == 0 && file->d_name[len] == '.' && is_video(file->d_name) && strcmp(file->d_name, except) != 0;
    closedir(dir);
    return used;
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
    if (!is_listed_card()) {
        walk_sdcard();
        return false;
    }

    char from[512], to[512];
    char label[VIDEO_NAME_LEN + 16];
    snprintf(label, sizeof(label), "%s%s", REC_hotPREFIX, pnode->label);
    for (int i = 2; label_is_used(label, ""); i++)
        snprintf(label, sizeof(label), "%s%s_%d", REC_hotPREFIX, pnode->label, i);

    snprintf(from, sizeof(from), "%s%s", MEDIA_FILES_DIR, pnode->filename);
    snprintf(to, sizeof(to), "%s%s.%s", MEDIA_FILES_DIR, label, pnode->ext);
    if (rename(from, to) != 0) {
        LOGE("can't rename %s", from);
        return false;
    }
    const char *const extras[] = {REC_packJPG, REC_packOSD, REC_packSRT};
    for (int i = 0; i < 3; i++) {
        snprintf(from, sizeof(from), "%s%s.%s", MEDIA_FILES_DIR, pnode->label, extras[i]);
        snprintf(to, sizeof(to), "%s%s.%s", MEDIA_FILES_DIR, label, extras[i]);
        rename(from, to);
    }
    snprintf(from, sizeof(from), "%s%s" REC_starSUFFIX, MEDIA_FILES_DIR, pnode->filename);
    snprintf(to, sizeof(to), "%s%s.%s" REC_starSUFFIX, MEDIA_FILES_DIR, label, pnode->ext);
    rename(from, to);

    walk_sdcard();
    return true;
}

// Deletes the video and everything that belongs to it, like the preview
static bool delete_with_extras(const char *filename) {
    char label[VIDEO_NAME_LEN], path[512];
    struct dirent **files;
    bool ok = true;

    snprintf(label, sizeof(label), "%s", filename);
    char *dot = strrchr(label, '.');
    if (!dot)
        return false;
    dot[1] = 0;
    const int len = strlen(label), name_len = strlen(filename);
    *dot = 0;
    const bool shared = label_is_used(label, filename);
    *dot = '.';

    const int count = scandir(MEDIA_FILES_DIR, &files, NULL, NULL);
    if (count < 0)
        return false;
    for (int i = 0; i < count; i++) {
        const char *name = files[i]->d_name;
        const bool own = strncmp(name, filename, name_len) == 0 && (!name[name_len] || name[name_len] == '.');
        if (own || (!shared && strncmp(name, label, len) == 0)) {
            snprintf(path, sizeof(path), "%s%s", MEDIA_FILES_DIR, name);
            if (unlink(path) != 0) {
                LOGE("can't delete %s", path);
                ok = false;
            }
        }
        free(files[i]);
    }
    free(files);
    return ok;
}

bool video_file_delete(int seq) {
    const bool ok = is_listed_card() && delete_with_extras(video_file_get(seq)->filename);
    sdcard_update_free_size();
    walk_sdcard();
    return ok;
}

static int delete_percent;

int video_files_delete_percent(void) {
    return delete_percent;
}

bool video_files_delete(const bool *wanted) {
    bool ok = true;
    delete_percent = 0;
    for (int i = 0; ok && i < media_db.count; i++) {
        if (wanted[i])
            ok = is_listed_card() && delete_with_extras(video_file_get(i)->filename);
        delete_percent = (i + 1) * 100 / media_db.count;
    }
    sync();
    sdcard_update_free_size();
    return ok;
}

#ifndef CUT_PROGRAM
#define CUT_PROGRAM "/mnt/app/app/record/cut"
#endif
#define CUT_SPARE (50LL << 20)

extern char **environ;
static char cut_part[600];
static long long cut_size;

int video_file_cut_percent(void) {
    const long long done = cut_part[0] ? fs_filesize(cut_part) : 0;
    return cut_size > 0 ? done >= cut_size ? 100 : done * 100 / cut_size : 0;
}

static bool copy_file(const char *from, const char *to) {
    char buf[4096];
    size_t n;
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    bool ok = out;
    while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0)
        ok = fwrite(buf, 1, n, out) == n;
    if (out && fclose(out) != 0)
        ok = false;
    if (in)
        fclose(in);
    return ok;
}

// Saves a part of a video next to it. The original stays as it is.
video_cut_t video_file_cut(const char *path, uint32_t start, uint32_t end, uint32_t length, char *label, int len) {
    char base[VIDEO_NAME_LEN], to[512], from_ms[16], to_ms[16], jpg[2][512];
    struct statvfs card;
    pid_t pid;
    int status;

    snprintf(base, sizeof(base), "%s", fs_basename(path));
    char *dot = strrchr(base, '.');
    if (!dot || !length || !is_listed_card())
        return VIDEO_CUT_FAILED;
    *dot = 0;
    snprintf(jpg[0], sizeof(jpg[0]), "%s%s." REC_packJPG, MEDIA_FILES_DIR, base);
    char *suffix = strstr(base, VIDEO_CUT_SUFFIX);
    if (suffix)
        *suffix = 0;
    snprintf(label, len, "%s" VIDEO_CUT_SUFFIX, base);
    for (int i = 2; label_is_used(label, ""); i++)
        snprintf(label, len, "%s" VIDEO_CUT_SUFFIX "_%d", base, i);
    snprintf(to, sizeof(to), "%s%s.%s", MEDIA_FILES_DIR, label, dot + 1);
    snprintf(jpg[1], sizeof(jpg[1]), "%s%s." REC_packJPG, MEDIA_FILES_DIR, label);

    // the start moves back to the last full picture
    cut_size = (long long)fs_filesize(path) * (end - start + 1000) / length;
    if (statvfs(MEDIA_FILES_DIR, &card) != 0 || (long long)card.f_bavail * card.f_frsize < cut_size + CUT_SPARE)
        return VIDEO_CUT_FULL;

    snprintf(cut_part, sizeof(cut_part), "%s.part", to);
    snprintf(from_ms, sizeof(from_ms), "%u", (unsigned)start);
    snprintf(to_ms, sizeof(to_ms), "%u", (unsigned)end);
    char *const args[] = {"cut", (char *)path, to, from_ms, to_ms, NULL};
    const bool ok = posix_spawn(&pid, CUT_PROGRAM, NULL, NULL, args, environ) == 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!ok) {
        LOGE("can't cut %s", path);
        unlink(cut_part); // when it crashed
    }
    cut_part[0] = 0;
    if (!ok || !is_listed_card())
        return VIDEO_CUT_FAILED;
    copy_file(jpg[0], jpg[1]);
    sdcard_update_free_size();
    return VIDEO_CUT_OK;
}

// Only names that the recorder gives, so marked and renamed videos are never found
static bool is_own_name(const char *name, bool *is_date) {
    const char *ext = strrchr(name, '.');
    if (!ext || (strcmp(ext + 1, REC_packTS) != 0 && strcmp(ext + 1, REC_packMP4) != 0))
        return false;

    const int len = ext - name, prefix = strlen(REC_packPREFIX);
    *is_date = len == 15 && strspn(name, "0123456789") == 8 && name[8] == '-' && strspn(name + 9, "0123456789") == 6;
    return *is_date || (strncmp(name, REC_packPREFIX, prefix) == 0 && len >= prefix + REC_packIndexLEN && strspn(name + prefix, "0123456789") == len - prefix);
}

static bool is_being_recorded(const char *path) {
    char current[512] = "";
    FILE *f = fopen(NOW_RECORDING_FILE, "r");
    if (f) {
        fgets(current, sizeof(current), f);
        fclose(f);
    }
    return strcmp(path, current) == 0;
}

#define CLOCK_WAS_SET 1704067200 // 2024, the clock starts in 2023 without a battery

// The clock can be wrong, so the names decide what is old if they can be compared
static bool is_older(const char *a, bool a_date, const char *b, bool b_date, bool dates_are_newer) {
    if (a_date != b_date) {
        const long a_time = changed_at(a), b_time = changed_at(b);
        if (a_time > CLOCK_WAS_SET && b_time > CLOCK_WAS_SET && a_time != b_time)
            return a_time < b_time;
        return a_date != dates_are_newer;
    }
    const int a_len = strrchr(a, '.') - a, b_len = strrchr(b, '.') - b; // .mp4 is longer than .ts
    if (a_len != b_len)
        return a_len < b_len;
    return strcmp(a, b) < 0;
}

// Never deletes the newest one, it could be the one that is being recorded
bool video_file_delete_oldest(bool dates_are_newer) {
    char oldest[2][VIDEO_NAME_LEN] = {"", ""}, path[512]; // numbers, dates

    DIR *dir = opendir(MEDIA_FILES_DIR);
    if (!dir)
        return false;
    for (struct dirent *file; (file = readdir(dir));) {
        bool date;
        if (!is_own_name(file->d_name, &date))
            continue;
        snprintf(path, sizeof(path), "%s%s", MEDIA_FILES_DIR, file->d_name);
        if (dvr_has_stars(path) || is_being_recorded(path))
            continue;
        if (!oldest[date][0] || is_older(file->d_name, date, oldest[date], date, dates_are_newer))
            snprintf(oldest[date], sizeof(oldest[date]), "%s", file->d_name);
    }
    const bool pick = !oldest[0][0] || (oldest[1][0] && is_older(oldest[1], true, oldest[0], false, dates_are_newer));
    const char *name = oldest[pick];
    bool is_newest = true;
    rewinddir(dir);
    for (struct dirent *file; (file = readdir(dir));) {
        bool date;
        if (is_own_name(file->d_name, &date) && is_older(name, pick, file->d_name, date, dates_are_newer))
            is_newest = false;
    }
    closedir(dir);
    if (!name[0] || is_newest)
        return false;

    LOGI("the card is full, deleting %s", name);
    return delete_with_extras(name);
}
