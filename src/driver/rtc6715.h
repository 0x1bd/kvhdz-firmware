#pragma once

#ifdef __cplusplus
extern "C" {
#endif
#include <stdbool.h>
typedef struct {
    void (*init)(bool power_on, bool audio_on);
    void (*set_ch)(int ch);
    float quality; // 0 = static, 1 = best
} rtc6715_t;

extern void *thread_rtc6715_rssi(void *ptr);

extern rtc6715_t rtc6715;
int rtc6715_get_rssi();
#ifdef __cplusplus
}
#endif
