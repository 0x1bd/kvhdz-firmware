#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "ui/page_common.h"

void source_open(source_t source);
void source_toggle();
void source_cycle();
bool source_has_tuner(void); // the built-in analog receiver is used, a module in the bay has its own channels

#ifdef __cplusplus
}
#endif
