/* Precision Pro has the same 9-byte joystick input shape as FFP, but no PID
 * force-feedback collection: do not advertise effects the device cannot do. */
#include "tusb.h"
#include "usb_report_ids.h"
#include "vendor/usb_descriptors.h"
#include "usb_profile_descriptors.h"

const uint8_t sidewiber_precision_report_descriptor[] = {
    SIDEWINDER_REPORT_DESC_INPUT_JOYSTICK(HID_REPORT_ID(REPORT_ID_INPUT_JOYSTICK))
};
const uint16_t sidewiber_precision_report_descriptor_size =
    (uint16_t)sizeof(sidewiber_precision_report_descriptor);

#if defined(SIDEWIBER_DEBUG_SERIAL)
/* Debug build: HID + CDC serial (see debug_serial.h). */
enum { ITF_NUM_HID_PRECISION, ITF_NUM_CDC_PRECISION, ITF_NUM_CDC_DATA_PRECISION, ITF_NUM_TOTAL_PRECISION };
#define PRECISION_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN + TUD_CDC_DESC_LEN)
#define PRECISION_EPNUM_HID 0x81
const uint8_t sidewiber_precision_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_PRECISION, 0, PRECISION_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_PRECISION, 0, HID_ITF_PROTOCOL_NONE,
                       sizeof(sidewiber_precision_report_descriptor),
                       PRECISION_EPNUM_HID, CFG_TUD_HID_EP_BUFSIZE, 1),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC_PRECISION, 4, 0x82, 8, 0x03, 0x83, 64)
};
#else
enum { ITF_NUM_HID_PRECISION, ITF_NUM_TOTAL_PRECISION };
#define PRECISION_CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)
#define PRECISION_EPNUM_HID 0x81
const uint8_t sidewiber_precision_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_PRECISION, 0,
                          PRECISION_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(ITF_NUM_HID_PRECISION, 0, HID_ITF_PROTOCOL_NONE,
                       sizeof(sidewiber_precision_report_descriptor),
                       PRECISION_EPNUM_HID, CFG_TUD_HID_EP_BUFSIZE, 1)
};
#endif
const uint16_t sidewiber_precision_configuration_descriptor_size =
    (uint16_t)sizeof(sidewiber_precision_configuration_descriptor);
