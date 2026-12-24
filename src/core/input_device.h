#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

typedef enum {
    RIGHT_CLICK = 0,
    RIGHT_LONG_PRESS = 1,
    RIGHT_DOUBLE_CLICK = 2
} right_button_t;

void input_device_init();
void tune_channel(uint8_t key);
void tune_channel_timer();
void tune_channel_confirm();
void exit_tune_channel();

// Analog channels are picked in two steps, first the band and then the channel.
#define TUNE_ANALOG_BAND_NUM 6
#define TUNE_ANALOG_BAND_CH  8
typedef struct {
    uint8_t channel;    // [1:48]
    bool is_band_step;  // true = selecting the band, false = selecting the channel
} tune_analog_t;
bool tune_analog_get(tune_analog_t *state); // return: true while the user is selecting
void rbtn_click(right_button_t click_type);

extern void (*btn_click_callback)();
extern void (*btn_press_callback)();

extern void (*rbtn_click_callback)();
extern void (*rbtn_press_callback)();
extern void (*rbtn_double_click_callback)();


extern void (*roller_callback)(uint8_t key);

#ifdef __cplusplus
}
#endif
