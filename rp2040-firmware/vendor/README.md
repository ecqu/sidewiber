# Vendored support files

This directory contains the PIO programs, USB HID/PID definitions and Pico SDK CMake import helper required to build Sidewiber without downloading project source files during configuration.

- `pico_sdk_import.cmake` is the Pico SDK import helper.
- `hid_pid.h` and parts of `usb_descriptors.h` originate from the PicoWinder / adapt-ffb-joy lineage; Sidewiber adds profile-specific macros and descriptor use around them.
- `ffb_handshake.pio` and `read_joystick.pio` preserve the base SideWinder handshake/input implementation.
- `read_wheel*.pio`, `read_joystick_rising.pio`, `read_extra_controllers.pio`, and `sidewinder_probe*.pio` contain the dedicated reader/detection paths used by the multi-profile firmware.

The build does not fetch files from the network. Do not overwrite this directory with a moving upstream branch without reviewing the diff and rerunning the host tests and hardware checks.
