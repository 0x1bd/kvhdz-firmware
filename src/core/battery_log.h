#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define BATTERY_MOST_FLIGHTS 500
#define BATTERY_MOST_NUMBER  99

// The batteries of the drone. Everything here needs lvgl_mutex.
typedef struct {
    int number; // 0 = without a number, below 0 = not answered yet
    float seconds, used, lowest, resistance; // resistance 0 = can't tell
    float last; // volts after the flight, without load
} battery_flight_log_t;

typedef struct {
    int flights;
    float used, lowest; // average and lowest of all
    float resistance;   // of the last flights
    bool worse;
} battery_summary_t;

void battery_log_init(void);
void battery_log_update(void);

int battery_log_count(void);
const battery_flight_log_t *battery_log_get(int index);
void battery_log_set_number(int index, int number);
void battery_log_remove(int index);
void battery_log_remove_number(int number);

int battery_log_numbers(int *numbers); // room for BATTERY_MOST_NUMBER + 1, flights without a number come last as 0
int battery_log_flights(int number, int *indexes); // room for BATTERY_MOST_FLIGHTS, oldest first
battery_summary_t battery_log_summary(int number);

// The question after landing
typedef struct {
    int number; // 0 = don't save
    int used, seconds;
} battery_question_t;

bool battery_log_question(battery_question_t *question);
bool battery_log_key(uint8_t key); // true = used for the question

#ifdef __cplusplus
}
#endif
