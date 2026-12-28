#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include "ui/menu_view.h"

// Something that takes the whole screen over the menu.
typedef struct {
    bool (*frame)(float dt, bool repaint); // returns true while something moves
    void (*key)(menu_key_t key);
} menu_screen_t;

void menu_open_screen(const menu_screen_t *screen); // NULL closes it

typedef struct {
    const char *title, *line; // no title: nothing to tell, close
    bool stay;                // cannot be closed
} menu_result_t;

typedef struct {
    const char *title, *line;
    menu_result_t (*run)(void); // in its own thread
    int (*progress)(void);      // percent, optional
    void (*cancel)(void);       // optional
    const char *ask, *ask_line; // optional, waits for a press first
} menu_work_t;

void menu_work(const menu_work_t *work);
bool menu_is_working(void);

void menu_open_videos(void);
void menu_open_batteries(void);
void menu_play(const char *file);
void menu_open_focus(void);

#ifdef __cplusplus
}
#endif
