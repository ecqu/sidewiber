#include "device_profile.h"

static device_profile_t active_profile = DEVICE_PROFILE_UNKNOWN;
static uint8_t active_gamepad_count;

void device_profile_init(void)
{
    /* USB personality is deliberately not selected until GamePort
     * identification succeeds. USB enumeration is delayed until then. */
    active_profile = DEVICE_PROFILE_UNKNOWN;
    active_gamepad_count = 0u;
}

bool device_profile_set(device_profile_t profile)
{
    switch (profile) {
        case DEVICE_PROFILE_UNKNOWN:
        case DEVICE_PROFILE_SIDEWINDER_FFP:
        case DEVICE_PROFILE_SIDEWINDER_WHEEL:
        case DEVICE_PROFILE_PRECISION_PRO:
        case DEVICE_PROFILE_GAMEPAD:
        case DEVICE_PROFILE_FREESTYLE_PRO:
            active_profile = profile;
            if (profile != DEVICE_PROFILE_GAMEPAD)
                active_gamepad_count = 0u;
            return true;
        default:
            return false;
    }
}

device_profile_t device_profile_get(void)
{
    return active_profile;
}

bool device_profile_set_gamepad_count(uint8_t count)
{
    if (active_profile != DEVICE_PROFILE_GAMEPAD || count < 1u || count > 4u)
        return false;
    active_gamepad_count = count;
    return true;
}

uint8_t device_profile_get_gamepad_count(void)
{
    return active_gamepad_count;
}

const char *device_profile_name(device_profile_t profile)
{
    switch (profile) {
        case DEVICE_PROFILE_SIDEWINDER_FFP: return "SideWinder Force Feedback Pro";
        case DEVICE_PROFILE_SIDEWINDER_WHEEL: return "SideWinder Force Feedback Wheel";
        case DEVICE_PROFILE_PRECISION_PRO: return "SideWinder Precision Pro";
        case DEVICE_PROFILE_GAMEPAD: return "SideWinder GamePad";
        case DEVICE_PROFILE_FREESTYLE_PRO: return "SideWinder FreeStyle Pro";
        case DEVICE_PROFILE_UNKNOWN:
        default: return "Unknown GamePort device";
    }
}
