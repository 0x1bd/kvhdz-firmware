#pragma once

#include <stdbool.h>

typedef struct {
    float time, volts, amps, mah; // seconds, below 0 = not readable. Needs only one of amps and mah
} battery_sample_t;

typedef struct {
    float start, end;   // seconds
    float used;         // mAh
    float lowest;       // volts
    float full;         // volts without load at the start
    float resistance;   // milliohms, 0 = can't tell
} battery_flight_t;

// Everything flown in one recording
typedef struct {
    float seconds, used, lowest, resistance;
    float first, last; // volts, without load
    bool landed;       // false = the recording has ended in the air
} battery_use_t;

bool battery_use(const battery_sample_t *samples, int count, battery_use_t *use); // false = not flown

// Returns the number of flights
int battery_flights(const battery_sample_t *samples, int count, battery_flight_t *flights, int most);
