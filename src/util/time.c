#include "time.h"

#include <sys/time.h>
#include <time.h>

uint32_t time_ms() {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now); // the system time can be changed in the menu

    const uint64_t now_ms = (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;

    static uint64_t start_ms = 0;
    if (start_ms == 0) {
        start_ms = now_ms;
    }

    return now_ms - start_ms;
}

uint32_t time_s() {
    struct timeval tv_now;
    gettimeofday(&tv_now, NULL);

    const uint64_t now_s = tv_now.tv_sec;

    static uint64_t start_s = 0;
    if (start_s == 0) {
        start_s = now_s;
    }

    return now_s - start_s;
}