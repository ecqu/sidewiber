#ifndef INPUT_FILTER_H
#define INPUT_FILTER_H
#include <stdint.h>
#include "joystick_report.h"
#include "device_profile.h"
void input_filter_reset(void);
void input_filter_make_snapshot(volatile const sidewiber_report_t *raw, uint8_t out[9]);
void input_filter_make_gamepad_snapshot(volatile const sidewiber_report_t *raw, uint8_t out[9]);
void input_filter_make_snapshot_for_profile(
    volatile const sidewiber_report_t *raw,
    uint8_t out[9],
    device_profile_t profile);
#endif
