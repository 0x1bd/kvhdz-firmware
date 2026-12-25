#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

typedef enum {
    MENU_KEY_NEXT,
    MENU_KEY_PREV,
    MENU_KEY_PRESS,
    MENU_KEY_HOLD,
    MENU_KEY_BACK,
} menu_key_t;

#ifdef HDZBOXPRO
void menu_init(void);
bool menu_is_open(void);
bool menu_is_live(void);
bool menu_is_at(const void *value); // the item for this setting is selected over the live video
bool menu_is_editing(void);
bool menu_takes_keys(void);
bool menu_owns_screen(void);
void menu_frame(void);
int menu_frame_wait_us(void);
void menu_release(void);
void menu_key(menu_key_t key);
void menu_show_channels(void);
void menu_fly(void);
void menu_autoscan(void);
#else
static inline bool menu_is_open(void) { return false; }
static inline bool menu_takes_keys(void) { return false; }
static inline bool menu_owns_screen(void) { return false; }
static inline void menu_frame(void) {}
static inline int menu_frame_wait_us(void) { return 0; }
static inline void menu_release(void) {}
static inline void menu_key(menu_key_t key) {}
#endif

#ifdef __cplusplus
}
#endif
