#pragma once

#include <stdint.h>

// White text has to be readable on them
#define MENU_COLOR_NAMES "Red", "Orange", "Green", "Blue", "Purple", "Pink"
static const uint32_t menu_colors[] = {0xE50012, 0xD04A00, 0x0B8A3E, 0x1766E8, 0x8A3FE6, 0xD6216F};
#define MENU_COLOR_COUNT ((int)(sizeof(menu_colors) / sizeof(menu_colors[0])))
