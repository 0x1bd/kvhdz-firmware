#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

typedef void menu_text_t(char *buf, int len, int value);

void reset_picture(void);

bool card_is_mounted(void);
bool card_is_inserted(void);
void delete_videos(void);
void repair_card(void);
void format_card(void);
void save_logging(void);
menu_text_t text_free, text_videos;

extern const char *const dial_names[], *const button_names[];
int get_roller(void), get_left_click(void), get_left_press(void);
int get_right_click(void), get_right_press(void), get_right_double_click(void);
void set_roller(int), set_left_click(int), set_left_press(int);
void set_right_click(int), set_right_press(int), set_right_double_click(int);
void save_buttons(void);

void calibrate_head_tracker(void);
menu_text_t text_head_tracker, text_position, text_alarm_angle;

extern const char *const thing_names[];
int get_thing(void), get_thing_shown(void), get_thing_x(void), get_thing_y(void);
void set_thing(int), set_thing_shown(int), set_thing_x(int), set_thing_y(int);
void save_thing(void);
void reset_things(void);
bool thing_is_low(void);

int get_hour(void), get_min(void), get_day(void), get_month(void), get_year(void);
void set_hour(int), set_min(int), set_day(int), set_month(int), set_year(int);
void save_clock(void);
menu_text_t text_clock, text_hour, text_minute, text_month;

void measure_silence(void);
void measure_signal(void);
menu_text_t text_silence, text_signal;

const char *const *firmware_files(void); // "No" and every file on the card
int get_firmware(void);
void set_firmware(int);
void install_firmware(void);
void reset_settings(void);
menu_text_t text_version, text_update;

#ifdef __cplusplus
}
#endif
