#!/usr/bin/env python3
"""Ensure the CDC-only descriptor source is compiled only for CDC diagnostics."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text()

base_sources = cmake.split("add_executable(sidewiber", 1)[1].split(")", 1)[0]
assert "usb_profile_descriptors_serial.c" not in base_sources
serial_block = cmake.split("if(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)", 1)[1].split("endif()", 1)[0]
assert "target_sources(sidewiber PRIVATE usb_profile_descriptors_serial.c)" in serial_block
assert "SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=1" in serial_block
assert 'pico_set_program_version(sidewiber "0.5.8")' in cmake

# Production descriptor callback selects the CDC configuration only under the
# same compile-time flag, so no reference remains in a normal HID build.
usb = (root / "usb_descriptors.c").read_text()
assert "#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)\n    return sidewiber_serial_configuration_descriptor;" in usb

print("CDC-only descriptor build guard checks: PASS")
