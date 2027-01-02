#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/app_state.h"

#define MENU_LIST_MAX 24

typedef enum {
    MENU_CHOICE,
    MENU_NUMBER,
    MENU_ACTION,
    MENU_LIST, // opens more entries
    MENU_LIVE, // the same over the live video
} menu_type_t;

typedef struct menu_item {
    const char *name;
    menu_type_t type;

    void *value;
    uint8_t size;
    bool is_bool;
    const char *section;
    const char *key;
    int (*get)(void); // instead of value
    void (*set)(int);

    const char *const *options;
    const char *const *(*choices)(void); // instead of options
    int (*usable)(void); // the options after these are gray
    const char *needs;   // what the gray ones need
    int min, max, step;

    void (*run)(void);
    bool confirm;

    const struct menu_item *items;
    int count;
    app_state_t state;
    int lines; // of the list over the live video

    const uint32_t *sample; // colors of the options, shown as an OSD

    bool (*shown)(void);
    void (*changed)(void);
    void (*saved)(void);
    void (*text)(char *buf, int len, int value);
} menu_item_t;

typedef struct {
    const char *name;
    const menu_item_t *items;
    int count;
} menu_topic_t;

extern const menu_topic_t menu_topics[];
extern const int menu_topic_count;

bool menu_item_shown(const menu_item_t *item);
const char *const *menu_item_options(const menu_item_t *item);
int menu_item_get(const menu_item_t *item);
void menu_item_set(const menu_item_t *item, int value); // not saved yet
void menu_item_save(const menu_item_t *item);
int menu_item_turn(const menu_item_t *item, int steps);
void menu_item_text(const menu_item_t *item, int value, char *buf, int len);

#ifdef __cplusplus
}
#endif
