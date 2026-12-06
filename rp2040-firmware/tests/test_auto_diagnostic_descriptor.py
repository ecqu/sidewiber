#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
desc = (root / "usb_profile_descriptors_diag.c").read_text()
usb = (root / "usb_descriptors.c").read_text()
cmake = (root / "CMakeLists.txt").read_text()
main = (root / "main.c").read_text()

assert "0x85, REPORT_ID_INPUT_JOYSTICK" in desc  # Explicit HID Report ID item
assert "0x95, 0x0F" in desc  # 15 payload bytes, plus HID report ID
assert "OUTPUT_SET_EFFECT" not in desc
assert "FEATURE_CREATE_NEW_EFFECT" not in desc
assert "SIDEWIBER_USB_PID_DIAG" in (root / "usb_profile_descriptors.h").read_text() and "0x4006u" in (root / "usb_profile_descriptors.h").read_text()
assert "return (uint8_t const *)&desc_device_diag;" in usb
assert "return sidewiber_diag_report_descriptor;" in usb
assert "return sidewiber_diag_configuration_descriptor;" in usb
assert "usb_profile_descriptors_diag.c" in cmake
assert "SIDEWIBER_AUTO_DIAGNOSTIC" in main
assert "snapshot[2] = (uint8_t)diagnostic_normal_count;" in main
assert "#define AUTO_DIAG_REPORT_SIZE 15u" in main
assert "snapshot[9u + i]" in main
assert "raw_packet >> (i * 8u)" in main
assert "AUTO_DIAG_REPORT_SIZE);" in main
assert "snapshot[4] = (uint8_t)diagnostic_id_count;" in main
assert "snapshot[5] = (uint8_t)(diagnostic_id_count >> 8);" in main
assert "snapshot[6] = diagnostic_stage;" in main
assert "if (gpio_get(PIN_TRIGGER))           flags |= (1u << 8);" in main
assert "if (gpio_get(PIN_CLK))               flags |= (1u << 9);" in main
assert "SW_ID_START_TIMEOUT_US 200u" in main

probe = (root / "vendor/sidewinder_probe.pio").read_text()
assert "wait 1 gpio 3" in probe
assert "jmp y-- id_trigger_pre" in probe
assert "jmp x-- id_tail_skip" in probe
assert "set pins, 1               ; readID(): m_trigger.setHigh()" in probe
assert "set pins, 0               ; readID(): m_trigger.setLow()" in probe
assert "set pindirs, 0" not in probe
assert "irq set 3" in probe and "irq set 2" in probe and "irq set 5" in probe

print("AUTO diagnostic 16-byte raw-packet HID report checks: PASS")
