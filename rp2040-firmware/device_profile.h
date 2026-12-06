#ifndef DEVICE_PROFILE_H
#define DEVICE_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

/* Physical controller identified on the GamePort interface. */
typedef enum {
    DEVICE_PROFILE_UNKNOWN = 0,
    DEVICE_PROFILE_SIDEWINDER_FFP = 1,
    DEVICE_PROFILE_SIDEWINDER_WHEEL = 2,
    DEVICE_PROFILE_PRECISION_PRO = 3,
    DEVICE_PROFILE_GAMEPAD = 4,
    DEVICE_PROFILE_FREESTYLE_PRO = 5
} device_profile_t;

void device_profile_init(void);
bool device_profile_set(device_profile_t profile);
device_profile_t device_profile_get(void);

/* Number of chained classic GamePads (1..4); zero for other profiles. */
bool device_profile_set_gamepad_count(uint8_t count);
uint8_t device_profile_get_gamepad_count(void);
const char *device_profile_name(device_profile_t profile);

#endif
