#include "tusb.h"
#include "usb_report_ids.h"
#include "vendor/usb_descriptors.h"
#include "usb_profile_descriptors.h"

/* Diagnostic-only vendor report, not a joystick input descriptor. The HID
 * payload is exactly 15 bytes; TinyUSB adds the one-byte report ID, so it
 * fits the configured 16-byte interrupt endpoint buffer. */
const uint8_t sidewiber_diag_report_descriptor[] = {
    0x06, 0x00, 0xFF,                         /* Usage Page (Vendor 0xFF00) */
    0x09, 0x01,                               /* Usage (1) */
    0xA1, 0x01,                               /* Collection (Application) */
    0x85, REPORT_ID_INPUT_JOYSTICK,          /* Report ID (1) */
    0x15, 0x00,                               /* Logical Minimum (0) */
    0x26, 0xFF, 0x00,                         /* Logical Maximum (255) */
    0x75, 0x08,                               /* Report Size (8) */
    0x95, 0x0F,                               /* Report Count (15 bytes) */
    0x09, 0x01,                               /* Usage (1) */
    0x81, 0x02,                               /* Input (Data, Variable, Absolute) */
    0xC0                                      /* End Collection */
};
const uint16_t sidewiber_diag_report_descriptor_size =
    (uint16_t)sizeof(sidewiber_diag_report_descriptor);

enum { ITF_NUM_HID_DIAG, ITF_NUM_TOTAL_DIAG };
#define DIAG_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)
#define DIAG_EPNUM_HID 0x81
const uint8_t sidewiber_diag_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_DIAG, 0, DIAG_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_DIAG, 0, HID_ITF_PROTOCOL_NONE,
                       sizeof(sidewiber_diag_report_descriptor),
                       DIAG_EPNUM_HID, CFG_TUD_HID_EP_BUFSIZE, 1)
};
const uint16_t sidewiber_diag_configuration_descriptor_size =
    (uint16_t)sizeof(sidewiber_diag_configuration_descriptor);
