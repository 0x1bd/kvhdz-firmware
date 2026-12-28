#include "ui/menu_screen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <lvgl/lvgl.h>

#include "core/battery_log.h"
#include "core/common.hh"
#include "ui/menu_draw.h"
#include "ui/menu_rows.h"
#include "ui/menu_spring.h"

#define LEFT      600
#define RIGHT     1240
#define FLOOR_Y   334
#define ROWS_Y    514
#define ROW_H     66
#define MOST_BARS 32
#define BAR_H     150
#define BAR_ROOM  40

typedef enum { BATTERIES,
               FLIGHTS, // and below them: delete the battery
               FLIGHT,  // what to do with it
               NUMBER,
               DELETE_FLIGHT,
               DELETE_BATTERY } level_t;

static const char *const actions[] = {"Change battery", "Delete flight"}, *const answers[] = {"Keep", "Delete"};

static level_t level;
static int at[DELETE_BATTERY + 1]; // the selected row of each level
static spring_t s_row, s_bar[MOST_BARS];

static int numbers[BATTERY_MOST_NUMBER + 1], number_count;
static int flights[BATTERY_MOST_FLIGHTS], flight_count; // oldest first

static bool on_flight(void) {
    return level != BATTERIES && level != DELETE_BATTERY && at[FLIGHTS] < flight_count;
}

static int row_count(void) {
    return level == BATTERIES ? number_count : level == FLIGHTS ? flight_count + 1
                                           : level == NUMBER    ? BATTERY_MOST_NUMBER + 1
                                                                : 2;
}

static void load(void) {
    number_count = battery_log_numbers(numbers);
    at[BATTERIES] = LV_CLAMP(0, at[BATTERIES], LV_MAX(0, number_count - 1));
    flight_count = number_count ? battery_log_flights(numbers[at[BATTERIES]], flights) : 0;
    at[FLIGHTS] = LV_CLAMP(0, at[FLIGHTS], flight_count);
}

static void go_to(level_t l, int row) {
    level = l;
    at[l] = row;
    load();
    spring_snap(&s_row, at[l]);
}

static int selected_flight(void) {
    return flights[at[FLIGHTS]];
}

static void name_of_number(int number, char *buf, int len) {
    if (number)
        snprintf(buf, len, "Battery %d", number);
    else
        snprintf(buf, len, "No number");
}

static void name_of_row(int i, char *buf, int len) {
    switch (level) {
    case BATTERIES:
        name_of_number(numbers[i], buf, len);
        break;
    case FLIGHTS:
        if (i < flight_count)
            snprintf(buf, len, "Flight %d", i + 1);
        else
            snprintf(buf, len, "%s", numbers[at[BATTERIES]] ? "Delete battery" : "Delete all");
        break;
    case NUMBER:
        name_of_number(i, buf, len);
        break;
    default:
        snprintf(buf, len, "%s", (level == FLIGHT ? actions : answers)[i]);
    }
}

static void draw_bars(void) {
    const int bars = LV_MIN(flight_count, MOST_BARS);
    const bool used = on_flight();
    const int selected = used ? at[FLIGHTS] : flight_count - 1;
    const int first = LV_CLAMP(0, selected - bars / 2, flight_count - bars);
    const float room = fminf(BAR_ROOM, (float)(RIGHT - LEFT) / bars);
    float most = used ? 100 : 50;

    for (int i = 0; i < flight_count; i++) {
        const battery_flight_log_t *f = battery_log_get(flights[i]);
        most = fmaxf(most, used ? f->used : f->resistance);
    }
    for (int i = 0; i < MOST_BARS; i++) {
        const battery_flight_log_t *f = i < bars ? battery_log_get(flights[first + i]) : NULL;
        const float value = !f ? 0 : used ? f->used
                                                  : f->resistance;
        const float h = spring_to(&s_bar[i], f ? 8 + BAR_H * value / most : 0, 460, 32);
        const uint32_t color = value <= 0 ? DRAW_TICK : first + i == selected ? DRAW_WHITE
                                                                              : DRAW_GRAY;
        draw_bar(LEFT + room * (i + .5f), FLOOR_Y - 7 - fmaxf(0, h), FLOOR_Y - 7, f ? room * .6f : 0, color);
    }
}

static void draw_line(int row, const char *name, const char *value) {
    const int y = ROWS_Y + row * ROW_H;
    draw_text(LEFT, y, 52, DRAW_LIGHT, false, 1, "%s", name);
    draw_text(RIGHT, y, 52, DRAW_WHITE, true, 1, "%s", value);
}

static void text_resistance(float value, char *buf, int len) {
    if (value > 0)
        snprintf(buf, len, "%.0f mOhm", value);
    else
        snprintf(buf, len, "Unknown");
}

// Next to the row it belongs to, or above when the row says something else
static void draw_main(const char *name, const char *value, uint32_t color) {
    const bool in_row = level == BATTERIES || (level == FLIGHTS && at[FLIGHTS] < flight_count);
    draw_text(LEFT, 134, 40, color, false, 1, "%s", name);
    draw_text(RIGHT, in_row ? ROWS_BASE_Y : 134, in_row ? 72 : 40, DRAW_WHITE, true, 1, "%s", value);
}

static void draw_battery(void) {
    const battery_summary_t s = battery_log_summary(numbers[at[BATTERIES]]);
    char text[24];

    text_resistance(s.resistance, text, sizeof(text));
    draw_main(s.worse ? "Resistance higher than before" : "Resistance", text, s.worse ? DRAW_RED : DRAW_LIGHT);
    snprintf(text, sizeof(text), "%d", s.flights);
    draw_line(0, "Flights", text);
    snprintf(text, sizeof(text), "%.0f mAh", s.used);
    draw_line(1, "Average use", text);
    snprintf(text, sizeof(text), "%.2f V", s.lowest);
    draw_line(2, "Lowest", text);
}

static void draw_flight(void) {
    const battery_flight_log_t *f = battery_log_get(selected_flight());
    const int seconds = lroundf(f->seconds);
    char text[24];

    snprintf(text, sizeof(text), "%.0f mAh", f->used);
    draw_main("Used", text, DRAW_LIGHT);
    snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    draw_line(0, "Time", text);
    snprintf(text, sizeof(text), "%.2f V", f->lowest);
    draw_line(1, "Lowest", text);
    text_resistance(f->resistance, text, sizeof(text));
    draw_line(2, "Resistance", text);
}

static void draw_title(void) {
    const int number = numbers[at[BATTERIES]], flight = at[FLIGHTS] + 1;
    char name[40];

    name_of_number(number, name, sizeof(name));
    if (level == BATTERIES)
        snprintf(name, sizeof(name), "Battery log");
    else if (level == FLIGHT)
        snprintf(name, sizeof(name), "Flight %d", flight);
    else if (level == NUMBER)
        snprintf(name, sizeof(name), "Battery of flight %d", flight);
    else if (level == DELETE_FLIGHT)
        snprintf(name, sizeof(name), "Delete flight %d?", flight);
    else if (level == DELETE_BATTERY && number)
        snprintf(name, sizeof(name), "Delete battery %d?", number);
    else if (level == DELETE_BATTERY)
        snprintf(name, sizeof(name), "Delete %d flights?", flight_count);
    draw_text(LEFT, 76, 52, DRAW_WHITE, false, 1, "%s", name);
}

static bool frame(float dt, bool repaint) {
    spring_to(&s_row, at[level], SPRING_TEXT);
    bool go = spring_step(&s_row, .0005f, dt);
    for (int i = 0; i < MOST_BARS; i++)
        go |= spring_step(&s_bar[i], .1f, dt);

    draw_slot(0);
    draw_logo();
    draw_slab(36, FLOOR_Y);
    if (!number_count) {
        draw_text(80, ROWS_BASE_Y, 92, DRAW_WHITE, false, 1, "No flights");
        draw_commit(repaint, 0, DRAW_HEIGHT);
        return false;
    }
    menu_rows_draw(&s_row, row_count(), 1, name_of_row);

    draw_slot(16);
    draw_bars();
    draw_slot(16 + MOST_BARS);
    draw_title();
    if (on_flight())
        draw_flight();
    else
        draw_battery();
    if (level == FLIGHT && at[FLIGHT] == 0) {
        char name[24];
        name_of_number(numbers[at[BATTERIES]], name, sizeof(name));
        draw_text(RIGHT, ROWS_BASE_Y, 72, DRAW_WHITE, true, 1, "%s", name);
    }
    draw_commit(repaint, 0, DRAW_HEIGHT);
    return go;
}

static void press(void) {
    const int row = at[level];

    if (!number_count) {
        menu_open_screen(NULL);
        return;
    }
    switch (level) {
    case BATTERIES:
        go_to(FLIGHTS, flight_count - 1); // the newest
        break;
    case DELETE_BATTERY:
        if (row) {
            battery_log_remove_number(numbers[at[BATTERIES]]);
            go_to(BATTERIES, at[BATTERIES]);
        } else {
            go_to(FLIGHTS, at[FLIGHTS]);
        }
        break;
    case FLIGHTS:
        go_to(row < flight_count ? FLIGHT : DELETE_BATTERY, 0);
        break;
    case FLIGHT:
        go_to(row ? DELETE_FLIGHT : NUMBER, row ? 0 : numbers[at[BATTERIES]]);
        break;
    case NUMBER:
    case DELETE_FLIGHT: {
        const int battery = numbers[at[BATTERIES]];
        if (level == NUMBER)
            battery_log_set_number(selected_flight(), row);
        else if (row)
            battery_log_remove(selected_flight());
        load();
        // the last flight of a battery takes it along
        if (number_count && numbers[at[BATTERIES]] == battery) {
            go_to(FLIGHTS, LV_MIN(at[FLIGHTS], flight_count - 1));
        } else {
            go_to(BATTERIES, at[BATTERIES]);
        }
        break;
    }
    }
}

static void back(void) {
    static const level_t above[] = {BATTERIES, BATTERIES, FLIGHTS, FLIGHT, FLIGHT, FLIGHTS};
    if (level == BATTERIES)
        menu_open_screen(NULL);
    else
        go_to(above[level], at[above[level]]);
}

static void key(menu_key_t key) {
    switch (key) {
    case MENU_KEY_NEXT:
    case MENU_KEY_PREV:
        at[level] = LV_CLAMP(0, at[level] + (key == MENU_KEY_NEXT ? 1 : -1), LV_MAX(0, row_count() - 1));
        if (level == BATTERIES)
            load();
        break;
    case MENU_KEY_PRESS:
        press();
        break;
    case MENU_KEY_BACK:
        back();
        break;
    case MENU_KEY_HOLD:
        menu_open_screen(NULL);
        break;
    }
}

static const menu_screen_t batteries_screen = {frame, key};

void menu_open_batteries(void) {
    go_to(BATTERIES, 0);
    menu_open_screen(&batteries_screen);
}
