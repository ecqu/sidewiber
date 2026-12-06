/* CDC-only AUTO discovery diagnostic interface. The device attaches at boot,
 * independently of GamePort classification, so unsupported/undetected devices
 * can still be diagnosed over USB serial. */
#include "tusb.h"

#define SERIAL_DIAG_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN)
enum {
    ITF_NUM_CDC_SERIAL_DIAG = 0,
    ITF_NUM_CDC_DATA_SERIAL_DIAG = 1,
    ITF_NUM_TOTAL_SERIAL_DIAG = 2
};
#define SERIAL_DIAG_EPNUM_CDC_NOTIF 0x81
#define SERIAL_DIAG_EPNUM_CDC_OUT   0x02
#define SERIAL_DIAG_EPNUM_CDC_IN    0x82

const uint8_t sidewiber_serial_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_SERIAL_DIAG, 0,
                          SERIAL_DIAG_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC_SERIAL_DIAG, 4,
                       SERIAL_DIAG_EPNUM_CDC_NOTIF, 8,
                       SERIAL_DIAG_EPNUM_CDC_OUT,
                       SERIAL_DIAG_EPNUM_CDC_IN, 64)
};
const uint16_t sidewiber_serial_configuration_descriptor_size =
    (uint16_t)sizeof(sidewiber_serial_configuration_descriptor);
