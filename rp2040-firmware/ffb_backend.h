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
/* The host stopped talking to us. A SideWinder keeps playing whatever effect
 * it was last given, so make sure nothing keeps pushing on the stick.
 *  - suspended: stop all playing effects, keep effect definitions/state.
 *  - detached : the USB link dropped; discard queued traffic and fully reset
 *               the device (the host re-initialises it when it reconnects). */
void ffb_backend_host_suspended(void);
void ffb_backend_host_detached(void);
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
