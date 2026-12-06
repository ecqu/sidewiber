# Sidewiber 0.5.0

**Sidewiber** is RP2040 firmware that connects supported Microsoft SideWinder Gameport controllers to a modern computer over USB. One firmware image automatically identifies the attached controller, starts the matching input/force-feedback path, and only then attaches USB.

The project supports the Force Feedback Pro, Force Feedback Wheel, Precision Pro, and up to four chained classic SideWinder GamePads. The GamePads appear to the host as separate joystick devices through one composite USB connection.

## At a glance

| Controller | USB identity | Host input | Force feedback | Validation status |
|---|---|---|---|---|
| SideWinder Force Feedback Pro | `CAFE:4004` | Joystick | FFB backend | Physically tested; effects confirmed |
| SideWinder Force Feedback Wheel | `CAFE:4005` | Wheel axes, separate accelerator/brake | Wheel FFB backend | Physically tested; effects confirmed |
| SideWinder Precision Pro | `CAFE:4007` | Joystick | None | Input path tested; cold-start detection caveat remains |
| Classic SideWinder GamePad (1–4 chained) | `CAFE:4008` | One HID joystick interface per pad | None | Single and two-pad operation physically tested; 3–4 pad chain host-tested |
| SideWinder FreeStyle Pro | — | Not enumerated | None | Recognized as unsupported; USB remains detached |

`CAFE` is retained as the project's existing development VID. The product IDs are kept for continuity with the validated firmware. Obtain an appropriate production VID before distributing hardware broadly; the product strings and project name do not grant ownership of a USB vendor ID.

## Features

- Automatic GamePort device identification with delayed USB enumeration.
- Dedicated input readers for FFB Pro, FFB Wheel, Precision Pro, and classic GamePad.
- One-to-four classic GamePads decoded independently from a daisy-chain packet.
- Independent GamePad HID interfaces, endpoints, and Linux input devices.
- Separate accelerator and brake axes on the FFB Wheel.
- Profile-specific FFB backends for FFB Pro and FFB Wheel.
- Input-only profiles never advertise or send FFB actuator commands.
- Host-side regression tests for decoders, packet classification, FFB translation, PIO/DMA structure, and USB descriptors.
- Optional HID and CDC diagnostics for discovery work.

## Build on CachyOS (Fish shell)

Requirements: Raspberry Pi Pico SDK (the known local setup used SDK 2.0.0), CMake, Ninja or Make, Python 3, and the ARM GNU embedded toolchain supplied/configured for the Pico SDK.

Set the SDK path and build the normal production AUTO firmware:

```fish
set -gx PICO_SDK_PATH ~/Projects/joystick/pico-sdk-2.0.0
set -gx CMAKE_POLICY_VERSION_MINIMUM 3.5

cmake -S . -B build-auto \
  -DSIDEWIBER_INPUT_PROFILE=AUTO \
  -DSIDEWIBER_AUTO_DIAGNOSTIC=OFF \
  -DSIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=OFF \
  -DSIDEWIBER_FFP_RISING_EDGE_READER=ON \
  -DSIDEWIBER_WHEEL_RISING_EDGE_READER=ON

cmake --build build-auto -j (nproc)
```

The output firmware is:

```text
build-auto/sidewiber.uf2
```

Copy the UF2 to the RP2040-Zero in BOOTSEL mode. Use a fresh build directory when changing CMake options; do not reuse a cache from a different profile or diagnostic personality.

The two rising-edge reader options are enabled in the command above because that is the tested multi-device configuration used during development. Their defaults remain OFF in CMake so the original reader paths can still be selected deliberately.

## Host tests

No Pico SDK is needed for the host regression suite:

```fish
./tests/run-host-tests.sh
```

The script builds temporary native test binaries, runs the C decoder/backend tests and the Python source/descriptor checks, and removes its temporary build directory afterward.

## USB identities

| VID:PID | Personality |
|---|---|
| `CAFE:4004` | Sidewiber Force Feedback Pro |
| `CAFE:4005` | Sidewiber Force Feedback Wheel |
| `CAFE:4006` | Temporary AUTO HID diagnostic |
| `CAFE:4007` | Sidewiber Precision Pro |
| `CAFE:4008` | Sidewiber GamePad / GamePads composite HID |
| `CAFE:400A` | Early CDC-only GamePort discovery diagnostic |

Production AUTO builds keep USB detached while the GamePort controller is being identified. Unsupported or invalid captures do not cause the firmware to enumerate as a different controller.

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

## Diagnostics

Diagnostic personalities are development tools, not normal production joystick firmware:

- `SIDEWIBER_AUTO_DIAGNOSTIC=ON` exposes the temporary HID monitor (`CAFE:4006`).
- `SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC=ON` exposes an early CDC-only monitor (`CAFE:400A`). It does **not** expose joystick HID at the same time.

Use a separate build directory and consult [`docs/DIAGNOSTICS.md`](docs/DIAGNOSTICS.md). Production builds must set both options OFF.

## Project layout

```text
Sidewiber-0.5.0/
├── CMakeLists.txt          # Pico SDK build and firmware target
├── *.c, *.h               # Active firmware modules
├── vendor/                 # Pico SDK helper, HID/PID definitions and PIO programs
├── tests/                  # Native tests and source/descriptor regression checks
├── docs/                   # Architecture, diagnostics and FFB notes
├── tools/                  # Spring-curve generation helper
├── LICENSE
├── CHANGELOG.md
└── VERSION
```

The archive contains the maintained firmware source, required support files, focused documentation, and host regression tests. Generated build products are not included.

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
