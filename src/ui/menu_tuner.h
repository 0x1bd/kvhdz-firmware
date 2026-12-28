#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MENU_TUNER_W 456
#define MENU_TUNER_H 108

// channel: 1 to 48 in the order of the analog table
void menu_tuner_draw(uint32_t *pixels, int channel, int freq, bool band_step);

// The question after landing in the same place, number 0 = don't save
void menu_tuner_draw_battery(uint32_t *pixels, int number, int used, int seconds);
