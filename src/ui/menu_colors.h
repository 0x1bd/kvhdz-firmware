#pragma once

#include <stdint.h>

// White text has to be readable on them
#define MENU_COLOR_NAMES "Red", "Orange", "Green", "Blue", "Purple", "Pink"
static const uint32_t menu_colors[] = {0xE50012, 0xD04A00, 0x0B8A3E, 0x1766E8, 0x8A3FE6, 0xD6216F};
// Bright enough over the video, red and orange are for warnings
#define OSD_COLOR_NAMES "White", "Yellow", "Green", "Blue", "Purple", "Pink"
static const uint32_t osd_colors[] = {0xFFFFFF, 0xF0FF4A, 0x5CFF7A, 0x6FC3FF, 0xC9A0FF, 0xFF9AD5};
#define OSD_COLOR_COUNT ((int)(sizeof(osd_colors) / sizeof(osd_colors[0])))

#define MENU_COLOR_COUNT ((int)(sizeof(menu_colors) / sizeof(menu_colors[0])))
