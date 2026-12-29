#pragma once

#include <stdbool.h>

typedef struct {
    float time, volts, amps, mah; // seconds, below 0 = not readable. Needs only one of amps and mah
} battery_sample_t;

// Everything flown until the signal was gone
typedef struct {
    float seconds, used, lowest, resistance;
    float first, last; // volts, without load
    bool landed;       // false = the signal was lost in the air
} battery_use_t;

bool battery_use(const battery_sample_t *samples, int count, battery_use_t *use); // false = not flown
