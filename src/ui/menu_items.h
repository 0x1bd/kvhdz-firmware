#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ui/ui_main_menu.h"

#define MENU_MAX_OPTIONS 6

typedef enum {
    MENU_CHOICE, // one of a few words
    MENU_NUMBER, // a number between min and max
    MENU_ACTION, // runs a function
    MENU_PAGE,   // opens a page of its own
} menu_type_t;

typedef struct {
    const char *name;
    menu_type_t type;

    // where the value lives and under which name it is saved
    void *value;
    uint8_t size;
    bool is_bool;
    const char *section;
    const char *key;

    const char *options[MENU_MAX_OPTIONS]; // MENU_CHOICE
    int min, max, step;                    // MENU_NUMBER

    void (*run)(void); // MENU_ACTION
    page_pack_t *page; // MENU_PAGE

    // all optional
    bool (*shown)(void);                         // only listed while this returns true
    void (*changed)(void);                       // makes a new value take effect
    void (*saved)(void);                         // runs after the value was saved
    void (*text)(char *buf, int len, int value); // own way to write a number
} menu_item_t;

typedef struct {
    const char *name;
    const menu_item_t *items;
    int count;
} menu_topic_t;

extern const menu_topic_t menu_topics[];
extern const int menu_topic_count;

bool menu_item_shown(const menu_item_t *item);
int menu_item_get(const menu_item_t *item);
void menu_item_set(const menu_item_t *item, int value); // takes effect right away, not saved yet
void menu_item_save(const menu_item_t *item);           // keeps it after a restart
int menu_item_turn(const menu_item_t *item, int steps); // the value after turning the dial
void menu_item_text(const menu_item_t *item, int value, char *buf, int len);

#ifdef __cplusplus
}
#endif
