#pragma once

#include <stdbool.h>
#include <stdint.h>

#define OSD_WIDTH  1280
#define OSD_HEIGHT 720

typedef struct {
    float volts, amps, mah; // below 0 = not readable
} osd_numbers_t;

// Where the numbers are, in the middle of the symbol after them
typedef struct {
    int pal, narrow, font;
    int volts_x, volts_y, amps_x, amps_y, mah_x, mah_y; // x = 0: not there
} osd_place_t;

// Reads voltage, current and used mAh from the OSD that Betaflight puts into analog video, wherever they are.
// Needs the voltage and one of the others. Looks at the known place first, narrow = 4:3
void osd_digits_start(bool pal, bool narrow, const osd_place_t *known);
void osd_digits_cancel(void);             // from another thread, ends a search
bool osd_digits_place(osd_place_t *place); // false = not sure yet
bool osd_digits_needs(int row);            // of the next picture
osd_numbers_t osd_digits_read(const uint8_t *picture);
