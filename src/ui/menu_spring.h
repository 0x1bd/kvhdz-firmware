#pragma once

#include <math.h>
#include <stdbool.h>

#define SPRING_TEXT 1600, 72 // softer ones move past the target and back

typedef struct {
    float p, v, target, stiffness, damping;
} spring_t;

static inline float spring_to(spring_t *s, float target, float stiffness, float damping) {
    s->target = target, s->stiffness = stiffness, s->damping = damping;
    return s->p;
}

static inline void spring_snap(spring_t *s, float value) {
    s->p = s->target = value;
    s->v = 0;
}

static inline bool spring_step(spring_t *s, float eps, float dt) {
    const int steps = (int)ceilf(dt / .004f);
    for (int k = 0; k < steps; k++) {
        s->v += ((s->target - s->p) * s->stiffness - s->v * s->damping) * dt / steps;
        s->p += s->v * dt / steps;
    }
    if (fabsf(s->target - s->p) >= eps || fabsf(s->v) >= eps * 10)
        return true;
    spring_snap(s, s->target);
    return false;
}
