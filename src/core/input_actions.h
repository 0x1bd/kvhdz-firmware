#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t id; // stored in the settings
    const char *name;
    union {
        void (*const btnFunction)();
        void (*const rollerFunction)(uint8_t);
    };
} action_t;

extern const action_t btnActions[];
extern const action_t rollerActions[];
extern const size_t btnActionCount;
extern const size_t rollerActionCount;

size_t input_action_index(const action_t *actions, size_t count, uint16_t id);
void input_actions_apply();

#ifdef __cplusplus
}
#endif
