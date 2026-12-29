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
#define DRAW_VIDEO  0x7F7F7F // the video is visible here
#define DRAW_SLAB_H 112
#define DRAW_HEIGHT 720

extern uint32_t draw_accent; // the color that was chosen, DRAW_RED is for warnings

// Every element has a fixed slot, only slots that differ from the last picture are repainted.
void draw_slot(int slot);
void draw_background(uint32_t color);
void draw_over_video(bool on); // nothing instead of the background
void draw_text(float x, float y, float size, uint32_t color, bool right, float alpha, const char *fmt, ...);
void draw_text_outlined(int x, int y, int size, uint32_t color, bool right, const char *text); // takes 5 slots
int draw_text_width(const char *text, int size);
float draw_text_fit(const char *text, float size, int width);
void draw_bar(float mid, float top, float bottom, float width, uint32_t color);
void draw_slab(float x, int y);
void draw_box(int x, int y, int w, int h, uint32_t color);
void draw_image(const uint32_t *pixels, int serial, int x, int y, int w, int h, float light); // new serial = new content
void draw_logo(void);
void draw_commit(bool all, int top, int bottom);                            // rows are multiples of 24
void draw_to(uint32_t *pixels, int x, int y, int w, int h, uint32_t color); // instead of to the screen
void draw_split(float open);                                                // 0 closed, 1 gone
void draw_split_even(float open);
void draw_keep(void);          // the last picture, for the next one
void draw_bar_out(float open); // the bar moves away, the rest fades

uint32_t draw_mix(uint32_t bg, uint32_t fg, float amount);

#ifdef __cplusplus
}
#endif
