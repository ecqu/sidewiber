# Sidewiber 0.5.8 (test 14) — build

Fish shell, SDK at /home/q/Projects/joystick/pico-sdk-2.0.0. Each variant gets its own version-named build directory.

```fish
cd rp2040-firmware-0.5.8

set -gx PICO_SDK_PATH /home/q/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5

# normal build
cmake -S . -B build-0.5.8 \
  -DSIDEWIBER_INPUT_PROFILE=AUTO \
  -DSIDEWIBER_AUTO_DIAGNOSTIC=OFF \
  -DSIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=OFF \
  -DSIDEWIBER_FFP_RISING_EDGE_READER=ON \
  -DSIDEWIBER_WHEEL_RISING_EDGE_READER=ON
cmake --build build-0.5.8 -j (nproc)

# debug build (serial port for FFP, Wheel and Precision Pro; not GamePad)
cmake -S . -B build-0.5.8-debug \
  -DSIDEWIBER_INPUT_PROFILE=AUTO \
  -DSIDEWIBER_AUTO_DIAGNOSTIC=OFF -DSIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=OFF \
  -DSIDEWIBER_FFP_RISING_EDGE_READER=ON -DSIDEWIBER_WHEEL_RISING_EDGE_READER=ON \
  -DSIDEWIBER_DEBUG_SERIAL=ON
cmake --build build-0.5.8-debug -j (nproc)

# serial-diagnostic build (CDC serial only, any device)
cmake -S . -B build-0.5.8-serialdiag -DSIDEWIBER_INPUT_PROFILE=AUTO -DSIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=ON
cmake --build build-0.5.8-serialdiag -j (nproc)
```

## What test 14 adds

Over test 13: GamePad chains of up to four pads in both modes. One-bit chains (15, 30, 45, 60 samples) are classified directly; three-bit chains of 3 or 4 pads (15, 20 samples) get three ID queries first and are then accepted when every pad's parity holds. Three and four pads are tested with simulated packets only.

## Test

1. GamePad: one and two pads, as before (3 and 4 if you get hold of them).
2. Precision Pro, FFB Pro and Wheel: quick enumeration check.

## Checks

Host tests: `bash tests/run-host-tests.sh`
