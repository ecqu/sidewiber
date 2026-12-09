#ifndef FFB_WHEEL_BACKEND_H
#define FFB_WHEEL_BACKEND_H

#include <stdbool.h>
#include <stdint.h>

void ffb_wheel_backend_init(void);
/* Queue the Wheel's startup/reset MIDI sequence after a valid Wheel packet
 * confirms the externally powered controller is connected. Safe to call once. */
void ffb_wheel_backend_device_ready(void);
/* Stop every playing effect (F3 Stop All) if the Wheel has been started.
 * Effect definitions are kept, so the host may restart them afterwards. */
void ffb_wheel_backend_stop_all(void);
#if defined(SIDEWIBER_DEBUG_SERIAL)
/* Debug serial `wf1`: send one F1 parameter write (address 0..0x3f, 14-bit
 * value) through the normal encoder, so the checksum and flag byte are right. */
bool ffb_wheel_backend_debug_f1(uint8_t id, uint8_t address, uint16_t value);
#endif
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
