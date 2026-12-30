# Sidewiber 0.5.8

**Sidewiber** is RP2040 firmware that connects Microsoft SideWinder Gameport controllers to a modern computer over USB. One firmware image identifies the attached controller, starts the matching input and force-feedback path, and only then attaches USB.

## Supported controllers

| Controller | USB ID | Force feedback | Status |
|---|---|---|---|
| Force Feedback Pro | `CAFE:4004` | Yes | Tested on hardware: input, effects, unplug/replug |
| Force Feedback Wheel | `CAFE:4005` | Yes | Tested on hardware: input, effects, unplug/replug |
| Precision Pro | `CAFE:4007` | No | Tested on hardware: input, unplug/replug |
| Classic GamePad, 1–4 chained | `CAFE:4008` | No | Chain tested on hardware; each pad is its own HID interface |
| FreeStyle Pro | — | No | Recognized as unsupported; USB stays detached |

`CAFE` is a development VID. Get a proper vendor ID before distributing hardware.

## Features

- Automatic identification; USB stays detached until a supported controller is found.
- Separate input readers for each controller, with accelerator and brake as separate Wheel axes.
- Separate force-feedback backends for the FFB Pro and the FFB Wheel; input-only controllers never send actuator commands.
- Unplug handling: input is released within 0.5 s and, after 2 s, the device detaches and re-discovers, so replugging or swapping controllers just works.
- Forces are stopped when the USB host suspends or disconnects.
- Parameter updates (force, period, offset) are latest-value-wins, so a game streaming updates cannot build up lag.
- Hardware watchdog.
- Optional debug serial port that logs MIDI bytes, host reports and frame statistics.
- Host test suite for decoders, FFB translation, transport, PIO/DMA structure and USB descriptors.

## Build

Needs the Pico SDK (2.0.0), CMake, Make or Ninja, Python 3 and the ARM embedded toolchain. Each version gets its own build directory:

```fish
set -gx PICO_SDK_PATH /home/q/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5

set -l ver (string trim < VERSION)
cmake -S . -B build-$ver \
  -DSIDEWIBER_INPUT_PROFILE=AUTO \
  -DSIDEWIBER_AUTO_DIAGNOSTIC=OFF \
  -DSIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=OFF \
  -DSIDEWIBER_FFP_RISING_EDGE_READER=ON \
  -DSIDEWIBER_WHEEL_RISING_EDGE_READER=ON
cmake --build build-$ver -j (nproc)
```

Flash `build-<version>/sidewiber.uf2` (for example `build-0.5.8/sidewiber.uf2`) to the RP2040-Zero in BOOTSEL mode. Use a fresh build directory whenever you change options.

The rising-edge reader options are the tested configuration; they default to OFF so the original readers stay selectable.

### Options

| Option | Default | Effect |
|---|---|---|
| `SIDEWIBER_INPUT_PROFILE` | `AUTO` | `AUTO`, or force `FFP` / `WHEEL` for recovery |
| `SIDEWIBER_WATCHDOG` | ON | Reset if the main loop stalls (`SIDEWIBER_WATCHDOG_MS`, 2000) |
| `SIDEWIBER_RESTART_ON_DISCONNECT` | ON | Detach and re-discover when a controller stops responding for `SIDEWIBER_DISCONNECT_MS` (2000) |
| `SIDEWIBER_RETRIGGER_US_FFP` / `_WHEEL` / `_GAMEPAD` / `_PP` | 700 / 700 / 700 / 3000 | Minimum idle time (us) between a packet's final clock edge and the next trigger, per device; the main limit on the poll rate. Measured limits are in `config.h` (FFP and Wheel: 350 works, 250 fails; GamePad: 250 works; Precision Pro: 1000 fails, 1300 lowest usable, jittery below 1500, default kept at 3000). `SIDEWIBER_RETRIGGER_US` sets every device without its own value |
| `SIDEWIBER_DEBUG_SERIAL` | OFF | Add a USB serial port to the FFP, Wheel and Precision Pro ([docs/DEBUG_SERIAL.md](docs/DEBUG_SERIAL.md)) |
| `SIDEWIBER_FFP_RUNTIME_PARITY` | OFF | Experimental: reject FFB Pro frames that fail parity from the first frame |
| `SIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE` | OFF | Experimental: translate Set Envelope for the Wheel (unverified addresses) |
| `SIDEWIBER_AUTO_DIAGNOSTIC` / `SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC` | OFF | Discovery diagnostics, development only ([docs/DIAGNOSTICS.md](docs/DIAGNOSTICS.md)) |

## Host tests

No Pico SDK needed (gcc and Python 3):

```fish
./tests/run-host-tests.sh
```

## Known limitations

- Wheel Enable/Disable Actuators and Pause/Continue are emulated (Stop All plus restart); the wheel's own F3 codes are unknown. A restarted finite effect begins again from the start.
- Wheel finite durations are limited to 32.7 s; longer ones are clamped.
- Wheel Friction is not offered; condition effects translate only the first axis block (no center offset, saturation or dead band).
- Wheel Ramp direction and the Set Envelope translation are not verified on hardware.
- The one-bit (33-sample) Wheel packet format is recognized but has no reader, so such a wheel does not enumerate.
- FreeStyle Pro is unsupported.
- Three- and four-pad GamePad chains are covered by host tests, not yet by hardware.
- The debug serial port is not available on the GamePad personality.

## USB identities

| VID:PID | Personality |
|---|---|
| `CAFE:4004` | Sidewiber Force Feedback Pro |
| `CAFE:4005` | Sidewiber Force Feedback Wheel |
| `CAFE:4006` | AUTO HID diagnostic |
| `CAFE:4007` | Sidewiber Precision Pro |
| `CAFE:4008` | Sidewiber GamePad (1–4 HID interfaces) |
| `CAFE:400A` | CDC-only discovery diagnostic |

## Classic GamePad mapping

Each GamePad contributes 15 bits. The decoder validates the even-XOR parity for each 15-bit section independently. Up to four sections can be captured in one chain packet.

The GamePad exposes ten buttons and two digital axes. The decoded button mask uses one bit per control:

| Bit | Mask | Button |
|---:|---:|---|
| 0 | `0x001` | A |
| 1 | `0x002` | B |
| 2 | `0x004` | C |
| 3 | `0x008` | X |
| 4 | `0x010` | Y |
| 5 | `0x020` | Z |
| 6 | `0x040` | Left trigger |
| 7 | `0x080` | Right trigger |
| 8 | `0x100` | Start |
| 9 | `0x200` | M |

The axes are centred at 511 and switch to 0 or 1023 at the digital directional extremes. Every chained GamePad has its own USB HID interface and its own input device on the host. A two-pad chain has been physically tested. The firmware and host tests cover up to four; three- and four-pad physical chains have not yet been confirmed.

## Hardware pin mapping

The active firmware pin assignments are defined in `config.h`:

| Signal | RP2040 GPIO |
|---|---:|
| MIDI TX | 0 |
| Trigger | 2 |
| GamePort clock | 3 |
| D0 | 4 |
| D1 | 5 |
| D2 | 6 |

The tested hardware uses an RP2040-Zero. The electrical interface and level conditioning must match the controller/GamePort design; do not connect GamePort signals directly to the RP2040 unless the interface circuitry is appropriate for the signal levels.

## Project layout

```text
rp2040-firmware/
├── CMakeLists.txt     # Pico SDK build
├── *.c, *.h           # Firmware modules
├── vendor/            # HID/PID definitions and PIO programs
├── tests/             # Native tests and source/descriptor checks
├── docs/              # Architecture, force feedback, debug serial, diagnostics
├── tools/             # Spring-curve generation helper
├── CHANGELOG.md
└── VERSION
```

Documentation: [architecture](docs/ARCHITECTURE.md), [Wheel force feedback](docs/FORCE_FEEDBACK.md), [FFB Pro](docs/FFB_PRO.md), [debug serial](docs/DEBUG_SERIAL.md), [diagnostics](docs/DIAGNOSTICS.md).

## Origins, technical references, and license

Sidewiber is an independent firmware project that builds on earlier open-source work and documented reverse-engineering of the Microsoft SideWinder family. The main projects and technical references are:

- **[PicoWinder](https://github.com/NolanNicholson/picowinder) — Nolan Nicholson.** The original RP2040 adapter project and the starting point for the GamePort interface, SideWinder communication, and USB HID/PID firmware lineage.
- **[PicoWinder FFB PRO](https://github.com/luckplat/PicoWinder-FFB-PRO) — luckplat.** A downstream continuation of PicoWinder with substantial Force Feedback Pro firmware development and fixes; an important immediate source in this firmware's history.
- **[adapt-ffb-joy](https://github.com/tloimu/adapt-ffb-joy) — tloimu and contributors.** AVR firmware and protocol reference for SideWinder Force Feedback Pro communication, USB PID behavior, MIDI commands, and related force-feedback handling. The [Wheel development branch](https://github.com/ej113/adapt-ffb-joy/tree/micro_pinout_wheeltest2_LOG) was also used as a reference for Wheel behavior.
- **[Necroware GamePort Adapter](https://github.com/necroware/gameport-adapter) — Necroware.** An independent implementation used as a reference for SideWinder packet acquisition, identification/read-ID sequencing, sampling, and controller decoding.
- **[Linux kernel SideWinder driver](https://github.com/torvalds/linux/blob/master/drivers/input/joystick/sidewinder.c) — `drivers/input/joystick/sidewinder.c`.** A key protocol reference for packet framing, mode and model identification, GamePad bit mapping, parity, and chained GamePad decoding. The driver is credited to Vojtech Pavlik and its contributors.

These links acknowledge project lineage and technical references; they do not imply endorsement or affiliation. Sidewiber's firmware, tests, and integration work are maintained independently. Individual source files retain applicable copyright and license notices.

The SideWinder names are used only to identify compatible controllers. Microsoft and SideWinder are trademarks of Microsoft Corporation; Sidewiber is an independent project and is not affiliated with or endorsed by Microsoft.

Sidewiber is distributed under the **GNU General Public License v3.0 (GPL-3.0)**. See [`LICENSE`](LICENSE). The referenced Linux kernel driver is marked GPL-2.0-or-later; its source is cited here as a protocol reference, and its own license notice remains with that work.
