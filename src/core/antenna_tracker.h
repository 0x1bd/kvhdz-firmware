#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "core/msp_displayport.h"

typedef enum {
    TRACKER_NO_GPS,
    TRACKER_NEAR,       // the drone has to be further away to know its direction
    TRACKER_UNCENTERED, // look at the drone and center
    TRACKER_ON,
} tracker_state_t;

void tracker_crsf(const uint8_t *frame, int size); // telemetry from the backpack
void tracker_read_osd(const uint16_t osd[HD_VMAX][HD_HMAX], uint32_t now);
tracker_state_t tracker_get_state(void);
int tracker_get_angle(float head); // -180 to 180, the drone is on the right if positive
bool tracker_center(float head);   // the pilot is looking at the drone
bool tracker_has_home(void);
bool tracker_set_home(void);          // where the drone is now

#ifdef __cplusplus
}
#endif
