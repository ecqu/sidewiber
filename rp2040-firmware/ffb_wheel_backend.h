#ifndef FFB_WHEEL_BACKEND_H
#define FFB_WHEEL_BACKEND_H

#include <stdbool.h>
#include <stdint.h>

void ffb_wheel_backend_init(void);
/* Queue the Wheel's startup/reset MIDI sequence after a valid Wheel packet
 * confirms the externally powered controller is connected. Safe to call once. */
void ffb_wheel_backend_device_ready(void);
void ffb_wheel_backend_handle_output(uint8_t report_id,
                                     const uint8_t *buffer,
                                     uint16_t length);
uint16_t ffb_wheel_backend_get_feature(uint8_t report_id,
                                       uint8_t *buffer,
                                       uint16_t buffer_length);
void ffb_wheel_backend_set_feature(uint8_t report_id,
                                   const uint8_t *buffer,
                                   uint16_t buffer_length);

#endif
