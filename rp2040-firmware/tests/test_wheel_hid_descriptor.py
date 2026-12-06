#!/usr/bin/env python3
"""Guard controller-specific HID descriptors used after delayed enumeration."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
ffp_source = (root / "usb_profile_descriptors_ffp.c").read_text(encoding="utf-8")
wheel_source = (root / "usb_profile_descriptors_wheel.c").read_text(encoding="utf-8")
wheel_hid = (root / "vendor/usb_descriptors.h").read_text(encoding="utf-8")

set_effect = "SIDEWINDER_REPORT_DESC_OUTPUT_SET_EFFECT(HID_REPORT_ID(REPORT_ID_OUTPUT_SET_EFFECT))"
set_envelope = "SIDEWINDER_REPORT_DESC_OUTPUT_SET_ENVELOPE(HID_REPORT_ID(REPORT_ID_OUTPUT_SET_ENVELOPE))"
set_periodic = "SIDEWINDER_REPORT_DESC_OUTPUT_SET_PERIODIC(HID_REPORT_ID(REPORT_ID_OUTPUT_SET_PERIODIC))"
set_condition = "SIDEWINDER_REPORT_DESC_OUTPUT_SET_CONDITION(HID_REPORT_ID(REPORT_ID_OUTPUT_SET_CONDITION))"
set_constant = "SIDEWINDER_REPORT_DESC_OUTPUT_SET_CONSTANT(HID_REPORT_ID(REPORT_ID_OUTPUT_SET_CONSTANT))"
set_ramp = "SIDEWINDER_REPORT_DESC_OUTPUT_SET_RAMP(HID_REPORT_ID(REPORT_ID_OUTPUT_SET_RAMP))"

for required in (set_effect, set_envelope, set_periodic, set_condition,
                 set_constant, set_ramp):
    if required not in wheel_source:
        raise SystemExit(f"Wheel PID descriptor missing {required}")
if wheel_source.index(set_envelope) > wheel_source.index(set_periodic):
    raise SystemExit("Wheel Set Envelope must precede Set Periodic")
for required in (set_effect, set_envelope, set_periodic, set_condition,
                 set_constant, set_ramp):
    if required not in ffp_source:
        raise SystemExit(f"FFP PID descriptor missing {required}")
if ffp_source.index(set_envelope) > ffp_source.index(set_periodic):
    raise SystemExit("FFP Set Envelope must precede Set Periodic")
if "#define SIDEWINDER_PID_EFFECT_TYPE_MAX 10" not in wheel_hid:
    raise SystemExit("Wheel effect list should expose ten implemented effect types")
wheel_types = wheel_hid.split("#if defined(SIDEWIBER_INPUT_PROFILE_WHEEL)", 1)[1].split("#else", 1)[0]
for usage in ("HID_USAGE_PID_ET_SPRING", "HID_USAGE_PID_ET_DAMPER",
              "HID_USAGE_PID_ET_RAMP", "HID_USAGE_PID_ET_INERTIA"):
    if usage not in wheel_types:
        raise SystemExit(f"Wheel effect usage missing {usage}")
print("USB personality descriptor tests: PASS (separate FFP/Wheel report sets)")
