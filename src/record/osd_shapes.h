#pragma once

#include <stdbool.h>
#include <stdint.h>

#define OSD_FONTS 10

// The part of the picture around a character. Rows have zeros after them, so that the compiler can
// take 8 pixels at once.
#define CELL_W      22
#define CELL_H      32
#define CELL_ROW    24
#define HALF_W      (CELL_W / 2) // in a picture of half the size
#define HALF_H      (CELL_H / 2)
#define HALF_ROW    16
#define QUARTER_W   (CELL_W / 4)
#define QUARTER_H   (CELL_H / 4)
#define QUARTER_ROW 8

#define SHAPE_SCALE 8192

enum { DOT = 10, // after the digits
       VOLT,
       AMP,
       MAH,
       SHAPES };

#define SYMBOLS 3 // volt, amp and mah

// What the characters look like in the picture: mean 0, squares add up to SHAPE_SCALE ^ 2
typedef struct {
    int16_t full[SHAPES][CELL_H * CELL_ROW];
    // On a bright or dark background only the black or the white part can be seen. Both are a mix of
    // full and this one, at these angles
    int16_t other[SHAPES][CELL_H * CELL_ROW];
    float black[SHAPES], white[SHAPES];
    int16_t half[SYMBOLS][HALF_H * HALF_ROW]; // for the search
    int16_t quarter[SYMBOLS][QUARTER_H * QUARTER_ROW];
    float alike[10][10]; // digits with each other, 1 = the same
} osd_shapes_t;

// Made when it is needed the first time, only for one thread
const osd_shapes_t *osd_shapes(int font, bool pal, bool narrow);
