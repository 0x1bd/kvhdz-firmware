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
    MENU_CHOICE,
    MENU_NUMBER,
    MENU_ACTION,
    MENU_PAGE,
} menu_type_t;

typedef struct {
    const char *name;
    menu_type_t type;

    void *value;
    uint8_t size;
    bool is_bool;
    const char *section;
    const char *key;

    const char *options[MENU_MAX_OPTIONS];
    int min, max, step;

    void (*run)(void);
    page_pack_t *page;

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
int menu_item_get(const menu_item_t *item);
void menu_item_set(const menu_item_t *item, int value); // not saved yet
void menu_item_save(const menu_item_t *item);
int menu_item_turn(const menu_item_t *item, int steps);
void menu_item_text(const menu_item_t *item, int value, char *buf, int len);

#ifdef __cplusplus
}
#endif
