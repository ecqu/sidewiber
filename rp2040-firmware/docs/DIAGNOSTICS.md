# Discovery diagnostics

Sidewiber has two optional AUTO diagnostic personalities. They are for firmware development and should not be used for normal joystick operation.

To watch a running controller (MIDI traffic, host reports, frame statistics) without giving up its normal HID device, use the debug serial build instead: [DEBUG_SERIAL.md](DEBUG_SERIAL.md).

## Early CDC serial monitor (`CAFE:400A`)

This mode enumerates a CDC serial interface immediately at boot and keeps GamePort discovery running even when no controller is recognized. It is CDC-only and does not expose joystick HID.

Build in a fresh directory:

```fish
set -gx PICO_SDK_PATH ~/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5
cmake -S . -B build-cdc-diag \
  -DSIDEWIBER_INPUT_PROFILE=AUTO \
  -DSIDEWIBER_AUTO_DIAGNOSTIC=OFF \
  -DSIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=ON \
  -DSIDEWIBER_FFP_RISING_EDGE_READER=ON \
  -DSIDEWIBER_WHEEL_RISING_EDGE_READER=ON
cmake --build build-cdc-diag -j (nproc)
```

The device appears as `CAFE:400A`. Find the port with `ls /dev/ttyACM*` and open it with:

```fish
picocom --baud 115200 /dev/ttyACM0
```

The diagnostic keeps the latest completed normal packet in RAM, so opening the serial terminal after boot is fine. CSV fields include packet sample counts, candidate profile, discovery stage, PIO/FIFO state, latest raw triplets, runtime packet counters and decoded GamePad values.

Important GamePad fields:

- `normal_n`: normal capture count; 5/10/15/20 triplets in 3-bit mode or 15/30/45/60 samples in 1-bit mode.
- `id_n`: additional identification sample count.
- `candidate`: `4` denotes a GamePad candidate.
- `mode`: `3` for three data lines or `1` for the one-bit fallback.
- `raw3`: captured triplets rendered as hex digits.
- `gp_buttons`: decoded 10-bit active-high button mask.
- `gp_x`, `gp_y`: decoded axes; `511` is centred, with digital ends at `0`/`1023`.
- `runtime_packets`, `runtime_valid`, `runtime_invalid`: reader/decoder counters.

One- and two-pad GamePad packets can be selected directly from their unambiguous lengths. Three- and four-pad lengths retain the ID exchange because those lengths are ambiguous with FreeStyle Pro.

The CDC serial monitor is not a production image. Set `SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=OFF` and `SIDEWIBER_AUTO_DIAGNOSTIC=OFF` for normal USB joystick enumeration.

## Temporary HID monitor (`CAFE:4006`)

Set `SIDEWIBER_AUTO_DIAGNOSTIC=ON` in a fresh AUTO build directory. This monitor exposes a compact HID diagnostic report while discovery continues. It is not the selected controller's normal HID descriptor and does not enable an FFB backend.

For report offsets, status flags and event stages, see the comments and report layout in `main.c` (`AUTO_DIAG_REPORT_SIZE`) and `usb_profile_descriptors_diag.c`.

## Production checks

For production HID, set both CMake options to OFF in the configure command: `SIDEWIBER_AUTO_DIAGNOSTIC=OFF` and `SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=OFF`. After flashing, check the selected PID with `lsusb`; for GamePads, use `lsusb -v -d cafe:4008` to inspect the number of HID interfaces. Inspect Linux input entries in `/proc/bus/input/devices` and test individual event nodes with `evtest`.
