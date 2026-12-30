/* The classic GamePad has ten buttons and two digital axes. It enumerates as a
 * Generic Desktop Game Pad (see SIDEWINDER_REPORT_DESC_INPUT_GAMEPAD). For
 * chained controllers TinyUSB exposes one HID interface per physical GamePad
 * so Linux creates an independent input device for each, as the kernel's own
 * sidewinder driver does. */
#define SIDEWIBER_INPUT_PROFILE_GAMEPAD 1
#include "tusb.h"
#include "usb_report_ids.h"
#include "vendor/usb_descriptors.h"
#include "usb_profile_descriptors.h"

const uint8_t sidewiber_gamepad_report_descriptor[] = {
    SIDEWINDER_REPORT_DESC_INPUT_GAMEPAD(HID_REPORT_ID(REPORT_ID_INPUT_JOYSTICK))
};
const uint16_t sidewiber_gamepad_report_descriptor_size =
    (uint16_t)sizeof(sidewiber_gamepad_report_descriptor);

#define GAMEPAD_CONFIG_LEN(n) (TUD_CONFIG_DESC_LEN + ((n) * TUD_HID_DESC_LEN))
#define GAMEPAD_HID_DESC(itf, str, ep) \
    TUD_HID_DESCRIPTOR((itf), (str), HID_ITF_PROTOCOL_NONE, \
                       sizeof(sidewiber_gamepad_report_descriptor), \
                       (ep), CFG_TUD_HID_EP_BUFSIZE, 1)

/* Keep the single-pad descriptor's interface/endpoint assignment stable. */
enum { ITF_NUM_HID_GAMEPAD_1, ITF_NUM_TOTAL_GAMEPAD_1 };
const uint8_t sidewiber_gamepad_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_GAMEPAD_1, 0,
                          GAMEPAD_CONFIG_LEN(1),
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_1, 0, 0x81)
};
const uint16_t sidewiber_gamepad_configuration_descriptor_size =
    (uint16_t)sizeof(sidewiber_gamepad_configuration_descriptor);

enum { ITF_NUM_HID_GAMEPAD_2A, ITF_NUM_HID_GAMEPAD_2B, ITF_NUM_TOTAL_GAMEPAD_2 };
const uint8_t sidewiber_gamepad_configuration_descriptor_2[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_GAMEPAD_2, 0,
                          GAMEPAD_CONFIG_LEN(2),
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_2A, 4, 0x81),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_2B, 5, 0x82)
};
const uint16_t sidewiber_gamepad_configuration_descriptor_2_size =
    (uint16_t)sizeof(sidewiber_gamepad_configuration_descriptor_2);

enum { ITF_NUM_HID_GAMEPAD_3A, ITF_NUM_HID_GAMEPAD_3B,
       ITF_NUM_HID_GAMEPAD_3C, ITF_NUM_TOTAL_GAMEPAD_3 };
const uint8_t sidewiber_gamepad_configuration_descriptor_3[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_GAMEPAD_3, 0,
                          GAMEPAD_CONFIG_LEN(3),
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_3A, 4, 0x81),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_3B, 5, 0x82),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_3C, 6, 0x83)
};
const uint16_t sidewiber_gamepad_configuration_descriptor_3_size =
    (uint16_t)sizeof(sidewiber_gamepad_configuration_descriptor_3);

enum { ITF_NUM_HID_GAMEPAD_4A, ITF_NUM_HID_GAMEPAD_4B,
       ITF_NUM_HID_GAMEPAD_4C, ITF_NUM_HID_GAMEPAD_4D,
       ITF_NUM_TOTAL_GAMEPAD_4 };
const uint8_t sidewiber_gamepad_configuration_descriptor_4[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL_GAMEPAD_4, 0,
                          GAMEPAD_CONFIG_LEN(4),
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_4A, 4, 0x81),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_4B, 5, 0x82),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_4C, 6, 0x83),
    GAMEPAD_HID_DESC(ITF_NUM_HID_GAMEPAD_4D, 7, 0x84)
};
const uint16_t sidewiber_gamepad_configuration_descriptor_4_size =
    (uint16_t)sizeof(sidewiber_gamepad_configuration_descriptor_4);
