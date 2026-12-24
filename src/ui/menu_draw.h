#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define DRAW_RED    0xE50012
#define DRAW_WHITE  0xFFFFFF
#define DRAW_LIGHT  0xD9D9D9
#define DRAW_GRAY   0x6D6D70
#define DRAW_DARK   0x48484B
#define DRAW_TICK   0x55555A
#define DRAW_SLAB_H 112

// Every element has a fixed slot, only slots that differ from the last picture are repainted.
void draw_slot(int slot);
void draw_text(float x, float y, float size, uint32_t color, bool right, float alpha, const char *fmt, ...);
int draw_text_width(const char *text, int size);
void draw_bar(float mid, float top, float bottom, float width, uint32_t color);
void draw_slab(float x, int y);
void draw_commit(bool all);
void draw_split(float open); // 0 closed, 1 gone

uint32_t draw_mix(uint32_t bg, uint32_t fg, float amount);

#ifdef __cplusplus
}
#endif
