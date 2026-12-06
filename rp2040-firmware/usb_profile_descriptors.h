#ifndef USB_PROFILE_DESCRIPTORS_H
#define USB_PROFILE_DESCRIPTORS_H

#include <stdint.h>

extern const uint8_t sidewiber_ffp_report_descriptor[];
extern const uint16_t sidewiber_ffp_report_descriptor_size;
extern const uint8_t sidewiber_ffp_configuration_descriptor[];
extern const uint16_t sidewiber_ffp_configuration_descriptor_size;

extern const uint8_t sidewiber_wheel_report_descriptor[];
extern const uint16_t sidewiber_wheel_report_descriptor_size;
extern const uint8_t sidewiber_wheel_configuration_descriptor[];
extern const uint16_t sidewiber_wheel_configuration_descriptor_size;

extern const uint8_t sidewiber_precision_report_descriptor[];
extern const uint16_t sidewiber_precision_report_descriptor_size;
extern const uint8_t sidewiber_precision_configuration_descriptor[];
extern const uint16_t sidewiber_precision_configuration_descriptor_size;

extern const uint8_t sidewiber_gamepad_report_descriptor[];
extern const uint16_t sidewiber_gamepad_report_descriptor_size;
extern const uint8_t sidewiber_gamepad_configuration_descriptor[];
extern const uint16_t sidewiber_gamepad_configuration_descriptor_size;
extern const uint8_t sidewiber_gamepad_configuration_descriptor_2[];
extern const uint16_t sidewiber_gamepad_configuration_descriptor_2_size;
extern const uint8_t sidewiber_gamepad_configuration_descriptor_3[];
extern const uint16_t sidewiber_gamepad_configuration_descriptor_3_size;
extern const uint8_t sidewiber_gamepad_configuration_descriptor_4[];
extern const uint16_t sidewiber_gamepad_configuration_descriptor_4_size;

#define SIDEWIBER_USB_VID            0xcafeu
#define SIDEWIBER_USB_PID_FFP        0x4004u
#define SIDEWIBER_USB_PID_WHEEL      0x4005u
#define SIDEWIBER_USB_PID_DIAG       0x4006u
#define SIDEWIBER_USB_PID_PRECISION  0x4007u
#define SIDEWIBER_USB_PID_GAMEPAD    0x4008u
#define SIDEWIBER_USB_PID_SERIAL_DIAG 0x400Au

extern const uint8_t sidewiber_diag_report_descriptor[];
extern const uint16_t sidewiber_diag_report_descriptor_size;
extern const uint8_t sidewiber_diag_configuration_descriptor[];
extern const uint16_t sidewiber_diag_configuration_descriptor_size;

extern const uint8_t sidewiber_serial_configuration_descriptor[];
extern const uint16_t sidewiber_serial_configuration_descriptor_size;

#endif
