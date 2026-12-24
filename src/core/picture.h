#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

void picture_apply(bool is_analog);
void change_oled_brightness(uint8_t key);

#ifdef __cplusplus
}
#endif
