#!/usr/bin/env python3
"""Guard the delayed production GamePad USB HID personality."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text()
main = (root / "main.c").read_text()
usb = (root / "usb_descriptors.c").read_text()
usb_header = (root / "usb_profile_descriptors.h").read_text()
gamepad_desc = (root / "usb_profile_descriptors_gamepad.c").read_text()
hid_header = (root / "vendor/usb_descriptors.h").read_text()
filter_source = (root / "input_filter.c").read_text()
tusb_config = (root / "tusb_config.h").read_text()

# Normal AUTO is the production mode: neither temporary diagnostic personality
# is enabled by default, and CDC is disabled unless the serial diagnostic is on.
assert 'option(SIDEWIBER_AUTO_DIAGNOSTIC "' in cmake
assert 'option(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC "' in cmake
assert 'option(SIDEWIBER_AUTO_DIAGNOSTIC "Enumerate a temporary FFP HID monitor while AUTO discovery continues" OFF)' in cmake
assert 'option(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC "Enumerate CDC serial immediately and stream AUTO/GamePad discovery diagnostics" OFF)' in cmake
assert "#define CFG_TUD_CDC 0" in tusb_config
assert "#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)" in tusb_config

# GamePad uses its own VID:PID and dynamically selected USB descriptors.
assert "#define SIDEWIBER_USB_PID_GAMEPAD 0x4008u" in " ".join(usb_header.split())
assert ".idProduct = SIDEWIBER_USB_PID_GAMEPAD" in usb
assert "if (profile == DEVICE_PROFILE_GAMEPAD)" in usb
assert "case DEVICE_PROFILE_GAMEPAD:" in usb
assert "? sidewiber_gamepad_report_descriptor : NULL" in " ".join(usb.split())
assert "return sidewiber_gamepad_configuration_descriptor" in usb
assert "sidewiber_gamepad_configuration_descriptor_2" in usb
assert "sidewiber_gamepad_configuration_descriptor_3" in usb
assert "sidewiber_gamepad_configuration_descriptor_4" in usb
assert "tud_hid_descriptor_report_cb(uint8_t instance)" in usb
assert "instance < device_profile_get_gamepad_count()" in usb
assert "SIDEWIBER_INPUT_PROFILE_GAMEPAD 1" in gamepad_desc
assert "SIDEWINDER_REPORT_DESC_INPUT_GAMEPAD" in gamepad_desc
assert "SIDEWINDER_REPORT_DESC_INPUT_JOYSTICK" not in gamepad_desc
assert "TUD_HID_DESCRIPTOR" in gamepad_desc
assert "0x81" in gamepad_desc and "0x82" in gamepad_desc
assert "0x83" in gamepad_desc and "0x84" in gamepad_desc
assert "CFG_TUD_HID 4" in tusb_config
assert "TUD_CDC_DESCRIPTOR" not in gamepad_desc
assert "defined(SIDEWIBER_INPUT_PROFILE_WHEEL) || defined(SIDEWIBER_INPUT_PROFILE_GAMEPAD)" in hid_header
assert "#define NUM_BUTTONS 10" in hid_header

# The GamePad declares a Game Pad (not Joystick) with the kernel driver's buttons.
assert "#include \"../gamepad_options.h\"" in hid_header
gp_all = hid_header.split("#define SIDEWINDER_REPORT_DESC_INPUT_GAMEPAD", 1)
gp_macro = gp_all[1].split("HID_COLLECTION_END", 1)[0]
gp_items = hid_header.split("#if SIDEWIBER_GAMEPAD_DPAD_HAT", 1)[1].split("#define SIDEWINDER_REPORT_DESC_INPUT_GAMEPAD", 1)[0]
hat_items, axes_items = gp_items.split("#else", 1)
assert "HID_USAGE(HID_USAGE_DESKTOP_GAMEPAD)" in gp_macro
assert "HID_USAGE_DESKTOP_JOYSTICK" not in gp_macro
assert "HID_USAGE_MIN(1)" in gp_macro and "HID_USAGE_MAX(8)" in gp_macro      # BTN_A..BTN_TR
assert "HID_USAGE_MIN(SIDEWIBER_GAMEPAD_BUTTONS89_FIRST)" in gp_macro        # Start+Mode or Select+Start
assert "HID_USAGE_MAX(SIDEWIBER_GAMEPAD_BUTTONS89_FIRST + 1)" in gp_macro
assert "#define SIDEWIBER_GAMEPAD_BUTTONS89_FIRST 11" in hid_header           # BTN_SELECT, BTN_START
assert "#define SIDEWIBER_GAMEPAD_BUTTONS89_FIRST 12" in hid_header           # BTN_START, BTN_MODE
for dropped in ("HID_USAGE_DESKTOP_RZ", "HID_USAGE_DESKTOP_SLIDER"):
    assert dropped not in gp_macro and dropped not in gp_items, dropped
# hat variant: hat switch data in the last byte, X/Y constant; axes variant: X/Y data, no hat
assert "HID_USAGE_DESKTOP_HAT_SWITCH" in hat_items and "HID_USAGE_DESKTOP_X" not in hat_items
assert "HID_USAGE_DESKTOP_X" in axes_items and "HID_USAGE_DESKTOP_Y" in axes_items
assert "HID_USAGE_DESKTOP_HAT_SWITCH" not in axes_items

# GamePad profile/count and its dynamic input reader must be configured before
# the production branch attaches TinyUSB.
start = main[main.index("static bool start_selected_device"):main.index("/* Necroware's Sidewinder::init()")]
assert "ffb_backend_select(profile)" in start
assert "device_profile_set(profile)" in start
assert "stream_sample_mode = sample_mode" in start
assert "stream_sample_count = (uint16_t)(((sample_mode == 3u) ? 5u : 15u) *" in start
assert "gamepad_count" in start
assert "&read_gamepad_program" in start
assert "&read_gamepad_1bit_program" in start
assert "read_gamepad_program_init" in start
assert "read_gamepad_1bit_program_init" in start
assert "if (sample_mode == 3u)" in start
assert "stream_sample_words[64]" in main and "stream_sample_bytes[64]" in main
assert start.index("device_profile_set(profile)") < start.index("tud_init(0u)")
assert "if (!usb_started)" in start

# The production main loop polls HID; the CDC diagnostic branch is distinct.
entry = main[main.index("int main(void)"):]
assert "#elif defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)" in entry
assert "#else hid_task();" in " ".join(entry.split())
assert "tud_hid_n_report(pad, REPORT_ID_INPUT_JOYSTICK" in main
assert "tud_hid_n_ready(pad)" in main
# hid_task() now serialises from a tear-free seqlock snapshot (pads[]), not the live IRQ-written array.
assert "report_snapshot(&cur, pads)" in main
assert "input_filter_make_gamepad_snapshot(&pads[pad]" in main
assert "input_filter_make_snapshot_for_profile(&cur, snapshot, device_profile_get())" in main

# The report path passes ten button bits and the decoded 10-bit X/Y values.
assert "out[0]=(uint8_t)buttons;out[1]=(uint8_t)(buttons>>8)" in filter_source
assert "out[2]=(uint8_t)s.x;out[3]=(uint8_t)(s.x>>8)" in filter_source
assert "out[4]=(uint8_t)s.y;out[5]=(uint8_t)(s.y>>8)" in filter_source

print("GamePad production HID enumeration checks: PASS (CAFE:4008, 1-4 independent HID interfaces, 10 buttons, X/Y, delayed attach)")
