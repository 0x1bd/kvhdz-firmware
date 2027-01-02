// Copies a part of a recording into a new file: cut <from> <to> <start ms> <end ms>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <libavformat/avformat.h>

#define MAX_STREAMS 8
#define LOOK_BACK   3000 // ms, there is a full picture every second
#define OSD_HEADER  40
#define OSD_FRAME   2124

static AVFormatContext *in, *out;
static int video = -1, streams[MAX_STREAMS];

static int fail(const char *what, int err) {
    char text[128] = "";
    av_strerror(err, text, sizeof(text));
    fprintf(stderr, "cut: %s: %s\n", what, text);
    return -1;
}

static int64_t to_ms(int64_t t, const AVStream *s) {
    return av_rescale_q(t, s->time_base, (AVRational){1, 1000});
}

static int64_t packet_time(const AVPacket *p) {
    return p->dts != AV_NOPTS_VALUE ? p->dts : p->pts;
}

static int seek(int64_t ms) {
    const AVStream *s = in->streams[video];
    const int64_t t = av_rescale_q(ms > LOOK_BACK ? ms - LOOK_BACK : 0, (AVRational){1, 1000}, s->time_base);
    return av_seek_frame(in, video, t + (s->start_time != AV_NOPTS_VALUE ? s->start_time : 0), AVSEEK_FLAG_BACKWARD);
}

// The last full picture before the start, or the first one after it
static int64_t find_start(AVPacket *p, int64_t first, int64_t start) {
    int64_t found = AV_NOPTS_VALUE;
    while (av_read_frame(in, p) >= 0) {
        const int64_t t = packet_time(p);
        const bool is_key = p->stream_index == video && (p->flags & AV_PKT_FLAG_KEY) && t != AV_NOPTS_VALUE;
        av_packet_unref(p);
        if (!is_key)
            continue;
        if (found != AV_NOPTS_VALUE && to_ms(t - first, in->streams[video]) > start)
            break;
        found = t;
        if (to_ms(t - first, in->streams[video]) >= start)
            break;
    }
    return found;
}

static int open_files(const char *from, const char *to, const char *format) {
    int err = avformat_open_input(&in, from, NULL, NULL);
    if (err < 0)
        return fail("open", err);
    if ((err = avformat_find_stream_info(in, NULL)) < 0)
        return fail("read", err);
    if ((err = avformat_alloc_output_context2(&out, NULL, format, to)) < 0)
        return fail("format", err);

    for (int i = 0; i < in->nb_streams && i < MAX_STREAMS; i++) {
        const AVStream *s = in->streams[i];
        const enum AVMediaType type = s->codecpar->codec_type;
        streams[i] = -1;
        if ((type != AVMEDIA_TYPE_VIDEO || video >= 0) && type != AVMEDIA_TYPE_AUDIO)
            continue;
        AVStream *copy = avformat_new_stream(out, NULL);
        if (!copy || avcodec_parameters_copy(copy->codecpar, s->codecpar) < 0)
            return fail("stream", AVERROR(ENOMEM));
        copy->codecpar->codec_tag = s->codecpar->codec_id == AV_CODEC_ID_HEVC ? MKTAG('h', 'v', 'c', '1') : 0;
        // unknown in ts files, and not saved in them either
        if (type == AVMEDIA_TYPE_AUDIO && !copy->codecpar->sample_rate)
            copy->codecpar->sample_rate = 48000;
        copy->time_base = s->time_base;
        copy->avg_frame_rate = s->avg_frame_rate;
        streams[i] = copy->index;
        if (type == AVMEDIA_TYPE_VIDEO)
            video = i;
    }
    if (video < 0)
        return fail("no video", AVERROR_STREAM_NOT_FOUND);
    if ((err = avio_open(&out->pb, to, AVIO_FLAG_WRITE)) < 0)
        return fail("create", err);
    return 0;
}

static int copy(AVPacket *p, int64_t from, int64_t first, int64_t end) {
    const AVStream *v = in->streams[video];
    bool started = false;
    int err, count = 0;

    while ((err = av_read_frame(in, p)) >= 0) {
        const int i = p->stream_index;
        const int64_t t = packet_time(p);
        if (i >= MAX_STREAMS || streams[i] < 0 || t == AV_NOPTS_VALUE) {
            av_packet_unref(p);
            continue;
        }
        const AVStream *s = in->streams[i];
        const int64_t zero = av_rescale_q(from, v->time_base, s->time_base);
        if (i == video && t >= from)
            started = true;
        if (i == video && to_ms(t - first, v) >= end) {
            av_packet_unref(p);
            break;
        }
        // sound can come a bit before or after its picture in the file
        if (t < zero || (i == video && !started) || to_ms(t - av_rescale_q(first, v->time_base, s->time_base), s) >= end) {
            av_packet_unref(p);
            continue;
        }
        const AVStream *o = out->streams[streams[i]];
        p->pts = p->pts == AV_NOPTS_VALUE ? t - zero : p->pts - zero;
        p->dts = t - zero;
        av_packet_rescale_ts(p, s->time_base, o->time_base);
        p->pos = -1;
        p->stream_index = o->index;
        count += i == video;
        if ((err = av_interleaved_write_frame(out, p)) < 0)
            return fail("write", err);
    }
    if (err < 0 && err != AVERROR_EOF)
        return fail("read", err);
    return count ? 0 : fail("nothing there", AVERROR_EOF);
}

static FILE *open_extra(const char *video_name, const char *ext, const char *mode) {
    char path[512];
    const char *dot = strrchr(video_name, '.');
    if (!dot)
        return NULL;
    snprintf(path, sizeof(path), "%.*s.%s", (int)(dot - video_name), video_name, ext);
    return fopen(path, mode);
}

static bool write_osd(FILE *to, uint8_t *frame, int64_t ms) {
    const uint32_t time = ms;
    memcpy(frame, &time, sizeof(time));
    return fwrite(frame, OSD_FRAME, 1, to) == 1;
}

// See core/osd_file.c
static bool cut_osd(FILE *from, FILE *to, int64_t start, int64_t end) {
    uint8_t header[OSD_HEADER], frame[OSD_FRAME], last[OSD_FRAME];
    bool has_last = false, started = false, ok;
    int64_t last_time = start;

    ok = fread(header, sizeof(header), 1, from) == 1 && fwrite(header, sizeof(header), 1, to) == 1;
    while (ok && fread(frame, sizeof(frame), 1, from) == 1) {
        uint32_t time;
        memcpy(&time, frame, sizeof(time));
        if (time >= end)
            break;
        if (time > start) {
            if (!started && has_last)
                ok = write_osd(to, last, 0);
            started = true;
            ok = ok && write_osd(to, frame, time - start);
            last_time = time;
        }
        memcpy(last, frame, sizeof(last));
        has_last = true;
    }
    if (!ok || !has_last)
        return false;
    if (!started)
        ok = write_osd(to, last, 0);
    return ok && (end <= last_time + 1 || write_osd(to, last, end - start));
}

static void write_srt_time(FILE *to, int64_t ms, const char *after) {
    fprintf(to, "%02d:%02d:%02d,%03d%s", (int)(ms / 3600000), (int)(ms / 60000 % 60), (int)(ms / 1000 % 60), (int)(ms % 1000), after);
}

static bool cut_srt(FILE *from, FILE *to, int64_t start, int64_t end) {
    char line[256];
    int t[8], count = 0;
    while (fgets(line, sizeof(line), from)) {
        if (sscanf(line, "%d:%d:%d,%d --> %d:%d:%d,%d", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5], &t[6], &t[7]) != 8)
            continue;
        const int64_t a = ((t[0] * 60 + t[1]) * 60 + t[2]) * 1000LL + t[3], b = ((t[4] * 60 + t[5]) * 60 + t[6]) * 1000LL + t[7];
        if (b <= start || a >= end || !fgets(line, sizeof(line), from))
            continue;
        fprintf(to, "%d\n", ++count);
        write_srt_time(to, a > start ? a - start : 0, " --> ");
        write_srt_time(to, (b < end ? b : end) - start, "\n");
        fprintf(to, "%s\n", line);
    }
    return count && !ferror(to);
}

static void cut_extra(const char *from, const char *to, const char *ext, bool (*copy_part)(FILE *, FILE *, int64_t, int64_t), int64_t start, int64_t end) {
    FILE *a = open_extra(from, ext, "rb");
    if (!a)
        return;
    FILE *b = open_extra(to, ext, "wb");
    bool ok = b && copy_part(a, b, start, end);
    fclose(a);
    if (b && fclose(b) != 0)
        ok = false;
    if (b && !ok) {
        char path[512];
        snprintf(path, sizeof(path), "%.*s.%s", (int)(strrchr(to, '.') - to), to, ext);
        unlink(path);
    }
}

static int64_t real_start; // of the cut, it begins with a full picture

static int cut(const char *from, const char *to, const char *format, int64_t start, int64_t end) {
    int err;
    if (open_files(from, to, format) < 0)
        return -1;
    AVPacket *p = av_packet_alloc();
    const int64_t first = in->streams[video]->start_time != AV_NOPTS_VALUE ? in->streams[video]->start_time : 0;
    if (!p || (err = seek(start)) < 0)
        return fail("seek", p ? err : AVERROR(ENOMEM));
    const int64_t key = find_start(p, first, start);
    if (key == AV_NOPTS_VALUE)
        return fail("no full picture", AVERROR_EOF);
    if ((err = seek(start)) < 0)
        return fail("seek", err);
    if ((err = avformat_write_header(out, NULL)) < 0)
        return fail("header", err);
    if (copy(p, key, first, end) < 0)
        return -1;
    if ((err = av_write_trailer(out)) < 0)
        return fail("trailer", err);
    if ((err = avio_closep(&out->pb)) < 0)
        return fail("close", err);
    real_start = to_ms(key - first, in->streams[video]);
    printf("%lld\n", (long long)real_start);
    return 0;
}

int main(int argc, char *argv[]) {
    char part[512];
    if (argc != 5) {
        fprintf(stderr, "cut <from> <to> <start ms> <end ms>\n");
        return 2;
    }
    av_log_set_level(AV_LOG_ERROR);
    const char *from = argv[1], *to = argv[2], *ext = strrchr(from, '.');
    const int64_t start = atoll(argv[3]), end = atoll(argv[4]);
    if (start < 0 || end <= start || access(to, F_OK) == 0) {
        fprintf(stderr, "cut: bad times or the file exists already\n");
        return 2;
    }
    const char *format = ext && !strcasecmp(ext, ".mp4") ? "mp4" : "mpegts";

    // Only a finished video gets its real name
    snprintf(part, sizeof(part), "%s.part", to);
    if (cut(from, part, format, start, end) < 0 || rename(part, to) != 0) {
        unlink(part);
        return 1;
    }
    cut_extra(from, to, "osd", cut_osd, real_start, end);
    cut_extra(from, to, "srt", cut_srt, real_start, end);
    sync();
    return 0;
}
