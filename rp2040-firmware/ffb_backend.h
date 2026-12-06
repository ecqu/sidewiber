#ifndef FFB_BACKEND_H
#define FFB_BACKEND_H

#include <stdbool.h>
#include <stdint.h>

#include "device_profile.h"

/* USB PID reports are common to all controllers. This module owns the
 * dispatch boundary between those reports and the physical-device FFB
 * protocol. FFP uses the existing A22 engine; Wheel uses its separate
 * periodic-wave MIDI backend. Precision Pro and gamepad FFB remain disabled.
 */
void ffb_backend_init(void);
/* Notify the selected physical device that a valid GamePort input frame was
 * received. Used to initialize the Wheel only after it is actually connected. */
void ffb_backend_device_ready(void);
bool ffb_backend_select(device_profile_t profile);
device_profile_t ffb_backend_active_profile(void);
void ffb_backend_set_autocenter(bool enabled);
void ffb_backend_handle_output(uint8_t report_id,
                               const uint8_t *buffer,
                               uint16_t length);
uint16_t ffb_backend_get_feature(uint8_t report_id,
                                 uint8_t *buffer,
                                 uint16_t buffer_length);
void ffb_backend_set_feature(uint8_t report_id,
                             const uint8_t *buffer,
                             uint16_t buffer_length);

#endif
