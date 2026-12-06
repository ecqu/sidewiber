#!/usr/bin/env python3
from pathlib import Path
root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
cmake = (root / "CMakeLists.txt").read_text()
usb = (root / "usb_descriptors.c").read_text()
serial = (root / "usb_profile_descriptors_serial.c").read_text()
tusb_config = (root / "tusb_config.h").read_text()

assert "option(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC" in cmake
assert "SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=1" in cmake
main_entry = main[main.index("int main(void)"):]
assert main_entry.index("tud_init(0u);") < main_entry.index("begin_normal_discovery();")
assert "serial_diag_task();" in main_entry
# The early-CDC build must not call a PP watchdog that is not part of this
# discovery-only firmware. Normal production returns to the established HID loop.
assert "precision_reader_watchdog_task" not in main
serial_branch = main_entry[main_entry.index("#elif defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)"):main_entry.index("#else", main_entry.index("#elif defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)"))]
assert "discovery_task();" in serial_branch and "serial_diag_task();" in serial_branch
assert "serial_diag_last_samples" in main
# Early CDC is attached once before discovery, and must not be reinitialized
# when the GamePad is eventually classified and its runtime reader is started.
start_fn = main[main.index("static bool start_selected_device"):main.index("/* Necroware's Sidewinder::init()")]
assert "if (!usb_started)" in start_fn
assert start_fn.count("tud_init(0u);") == 1
assert "tud_init(0u);\n    usb_started = true;\n    serial_diag_event = 0u;" in main_entry
assert "serial_diag_gamepad_valid" in main
assert "digital_mode_enable_sent" in main
assert "return NULL; /* The early diagnostic personality is CDC-only. */" in usb
assert "sidewiber_serial_configuration_descriptor" in usb
assert "TUD_CDC_DESCRIPTOR" in serial
assert "SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC" in tusb_config
assert "#define CFG_TUD_CDC 1" in tusb_config
assert "CFG_TUD_CDC=1" in cmake
assert "CFG_TUD_CDC_RX_BUFSIZE=64" in cmake
assert "CFG_TUD_CDC_TX_BUFSIZE=512" in cmake
assert "#define CFG_TUD_CDC_RX_BUFSIZE 64" in tusb_config
assert "#define CFG_TUD_CDC_TX_BUFSIZE 512" in tusb_config
assert "SIDEWIBER_USB_PID_SERIAL_DIAG 0x400Au" in (root / "usb_profile_descriptors.h").read_text()
print("GamePad early-CDC discovery diagnostic checks: PASS")
