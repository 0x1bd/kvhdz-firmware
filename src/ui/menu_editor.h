#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include "ui/menu_items.h"

// Settings over the live video. While a value is changed, only that one is shown.

typedef struct {
    int y, h; // multiples of 24
} menu_rows_t;

menu_rows_t menu_editor_place(int lines, bool editing); // over as little of the OSD as possible
bool menu_editor_step(float dt);                                   // returns true while something moves
void menu_editor_list(menu_rows_t rows, const menu_item_t *const *items, int count, int selected, int lines, bool snap);
void menu_editor_value(menu_rows_t rows, const menu_item_t *item, int lines, bool snap);

#ifdef __cplusplus
}
#endif
