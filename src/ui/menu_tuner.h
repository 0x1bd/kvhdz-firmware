#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MENU_TUNER_W 672
#define MENU_TUNER_H 192

// channel: 1 to 48 in the order of the analog table
void menu_tuner_draw(uint32_t *pixels, int channel, int freq, bool band_step);
