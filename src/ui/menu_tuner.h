#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MENU_TUNER_W 456
#define MENU_TUNER_H 108

// channel: 1 to 48 in the order of the analog table
void menu_tuner_draw(uint32_t *pixels, int channel, int freq, bool band_step);
