/* Runtime USB personality selection. Production TinyUSB initialization is
 * delayed until GamePort discovery selects a supported device. The dedicated
 * AUTO serial diagnostic build instead attaches its CDC-only descriptor at
 * boot so an unrecognized GamePad can still be diagnosed. */
#include "tusb.h"
#include "bsp/board_api.h"

#include "device_profile.h"
#include "usb_profile_descriptors.h"

#include <string.h>

/* The debug serial build adds a CDC interface (with an IAD) to the FFP, Wheel
 * and Precision Pro personalities, so those device descriptors are composite. */
#if defined(SIDEWIBER_DEBUG_SERIAL)
#define SW_DEBUG_DEV_CLASS    0xEF
#define SW_DEBUG_DEV_SUBCLASS 0x02
#define SW_DEBUG_DEV_PROTOCOL 0x01
#else
#define SW_DEBUG_DEV_CLASS    0x00
#define SW_DEBUG_DEV_SUBCLASS 0x00
#define SW_DEBUG_DEV_PROTOCOL 0x00
#endif

#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
static const tusb_desc_device_t desc_device_serial_diag = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x02, /* CDC Communications Device Class */
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = SIDEWIBER_USB_VID,
    .idProduct = SIDEWIBER_USB_PID_SERIAL_DIAG,
    .bcdDevice = 0x0050,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};
#elif !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
static const tusb_desc_device_t desc_device_ffp = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = SW_DEBUG_DEV_CLASS,
    .bDeviceSubClass = SW_DEBUG_DEV_SUBCLASS,
    .bDeviceProtocol = SW_DEBUG_DEV_PROTOCOL,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = SIDEWIBER_USB_VID,
    .idProduct = SIDEWIBER_USB_PID_FFP,
    .bcdDevice = 0x0050,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};

#else
static const tusb_desc_device_t desc_device_diag = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = SIDEWIBER_USB_VID,
    .idProduct = SIDEWIBER_USB_PID_DIAG,
    .bcdDevice = 0x0050,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};

#endif

#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC) && !defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
static const tusb_desc_device_t desc_device_wheel = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = SW_DEBUG_DEV_CLASS,
    .bDeviceSubClass = SW_DEBUG_DEV_SUBCLASS,
    .bDeviceProtocol = SW_DEBUG_DEV_PROTOCOL,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = SIDEWIBER_USB_VID,
    .idProduct = SIDEWIBER_USB_PID_WHEEL,
    .bcdDevice = 0x0050,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};

static const tusb_desc_device_t desc_device_precision = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = SW_DEBUG_DEV_CLASS,
    .bDeviceSubClass = SW_DEBUG_DEV_SUBCLASS,
    .bDeviceProtocol = SW_DEBUG_DEV_PROTOCOL,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = SIDEWIBER_USB_VID,
    .idProduct = SIDEWIBER_USB_PID_PRECISION,
    .bcdDevice = 0x0050,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};

static const tusb_desc_device_t desc_device_gamepad = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = SIDEWIBER_USB_VID,
    .idProduct = SIDEWIBER_USB_PID_GAMEPAD,
    .bcdDevice = 0x0050,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};
#endif

uint8_t const *tud_descriptor_device_cb(void)
{
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    return (uint8_t const *)&desc_device_serial_diag;
#elif defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    return (uint8_t const *)&desc_device_diag;
#else
    device_profile_t profile = device_profile_get();
    if (profile == DEVICE_PROFILE_SIDEWINDER_FFP)
        return (uint8_t const *)&desc_device_ffp;
    if (profile == DEVICE_PROFILE_SIDEWINDER_WHEEL)
        return (uint8_t const *)&desc_device_wheel;
    if (profile == DEVICE_PROFILE_PRECISION_PRO)
        return (uint8_t const *)&desc_device_precision;
    if (profile == DEVICE_PROFILE_GAMEPAD)
        return (uint8_t const *)&desc_device_gamepad;
    return NULL;
#endif
}

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    (void)instance;
    return NULL; /* The early diagnostic personality is CDC-only. */
#elif defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    return sidewiber_diag_report_descriptor;
#else
    switch (device_profile_get()) {
        case DEVICE_PROFILE_SIDEWINDER_FFP:
            return sidewiber_ffp_report_descriptor;
        case DEVICE_PROFILE_SIDEWINDER_WHEEL:
            return sidewiber_wheel_report_descriptor;
        case DEVICE_PROFILE_PRECISION_PRO:
            return sidewiber_precision_report_descriptor;
        case DEVICE_PROFILE_GAMEPAD:
            return (instance < device_profile_get_gamepad_count()) ?
                sidewiber_gamepad_report_descriptor : NULL;
        default:
            return NULL;
    }
#endif
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    return sidewiber_serial_configuration_descriptor;
#elif defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    return sidewiber_diag_configuration_descriptor;
#else
    switch (device_profile_get()) {
        case DEVICE_PROFILE_SIDEWINDER_FFP:
            return sidewiber_ffp_configuration_descriptor;
        case DEVICE_PROFILE_SIDEWINDER_WHEEL:
            return sidewiber_wheel_configuration_descriptor;
        case DEVICE_PROFILE_PRECISION_PRO:
            return sidewiber_precision_configuration_descriptor;
        case DEVICE_PROFILE_GAMEPAD:
            switch (device_profile_get_gamepad_count()) {
                case 1u: return sidewiber_gamepad_configuration_descriptor;
                case 2u: return sidewiber_gamepad_configuration_descriptor_2;
                case 3u: return sidewiber_gamepad_configuration_descriptor_3;
                case 4u: return sidewiber_gamepad_configuration_descriptor_4;
                default: return NULL;
            }
        default:
            return NULL;
    }
#endif
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    static uint16_t descriptor[33];
    const char *text = NULL;
    size_t count;
    (void)langid;

    switch (index) {
        case 0:
            descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8) | 4u);
            descriptor[1] = 0x0409u;
            return descriptor;
        case 1:
            text = "Sidewiber";
            break;
        case 2:
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
            text = "GamePad Discovery Diagnostic";
#elif defined(SIDEWIBER_AUTO_DIAGNOSTIC)
            text = "Auto Diagnostic";
#else
            if (device_profile_get() == DEVICE_PROFILE_SIDEWINDER_FFP)
                text = "Force Feedback Pro";
            else if (device_profile_get() == DEVICE_PROFILE_SIDEWINDER_WHEEL)
                text = "Force Feedback Wheel";
            else if (device_profile_get() == DEVICE_PROFILE_PRECISION_PRO)
                text = "Precision Pro";
            else if (device_profile_get() == DEVICE_PROFILE_GAMEPAD)
                text = (device_profile_get_gamepad_count() > 1u) ?
                    "GamePads" : "GamePad";
            else
                return NULL;
#endif
            break;
        case 3:
            count = board_usb_get_serial(descriptor + 1, 32u);
            descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2u * count + 2u));
            return descriptor;
        case 4:
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
            text = "CDC GamePort Discovery";
            break;
#else
#if defined(SIDEWIBER_DEBUG_SERIAL)
            if (device_profile_get() == DEVICE_PROFILE_SIDEWINDER_FFP ||
                device_profile_get() == DEVICE_PROFILE_SIDEWINDER_WHEEL ||
                device_profile_get() == DEVICE_PROFILE_PRECISION_PRO) {
                text = "Sidewiber Debug Serial";
                break;
            }
#endif
            if (device_profile_get() == DEVICE_PROFILE_GAMEPAD &&
                device_profile_get_gamepad_count() > 1u) { text = "GamePad 1"; break; }
            return NULL;
#endif
        case 5:
        case 6:
        case 7:
#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC) && !defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
            if (device_profile_get() == DEVICE_PROFILE_GAMEPAD &&
                device_profile_get_gamepad_count() >= (uint8_t)(index - 3u)) {
                static const char *const gamepad_interfaces[] = {
                    "GamePad 1", "GamePad 2", "GamePad 3", "GamePad 4"
                };
                text = gamepad_interfaces[index - 4u];
                break;
            }
#endif
            return NULL;
        default:
            return NULL;
    }

    count = strlen(text);
    if (count > 31u)
        count = 31u;
    for (size_t i = 0u; i < count; ++i)
        descriptor[1u + i] = (uint16_t)(uint8_t)text[i];
    descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2u * count + 2u));
    return descriptor;
}
