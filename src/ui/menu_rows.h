#pragma once

#include "ui/menu_spring.h"

#define ROWS_BASE_Y 412 // of the selected row

// The list on the left of a screen, takes 10 slots
void menu_rows_draw(const spring_t *position, int count, float alpha, void (*name)(int i, char *buf, int len));
