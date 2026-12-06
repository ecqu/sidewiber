# Changelog

## 0.5.0 — Sidewiber project baseline

This is the first independently branded and cleaned Sidewiber release. It packages the validated multi-device firmware baseline formerly tracked as Sidewiber the 0.5.0 baseline, without changing the SideWinder packet formats, validated input decoders, FFB backend behavior, or USB product IDs.

- Give the project, CMake target, UF2 output and USB manufacturer string the Sidewiber identity; use concise controller model names in USB product strings to avoid a duplicated brand in host device names.
- Set firmware version to `0.5.0` and output `sidewiber.uf2`.
- Rename CMake options and firmware compile-time switches to the `SIDEWIBER_*` namespace.
- Make the active multi-device firmware the project root and remove obsolete A22 binary/rebuild artifacts, duplicate legacy sources, historical intermediate modules, and superseded step ZIP material.
- Retain the complete active source, PIO readers, USB descriptors, FFB modules, host tests, GPL-3.0 license, and focused development documentation.
- Preserve the existing development VID/PIDs for continuity: `CAFE:4004`, `4005`, `4006`, `4007`, `4008`, and `400A`.

### Functional baseline carried into 0.5.0

- FFB Pro and FFB Wheel input/force-feedback paths.
- Precision Pro input-only path.
- Classic SideWinder GamePad with ten buttons, two digital axes, and one-to-four independent HID interfaces for a chain.
- Two chained GamePads have been physically tested together.
- Host regression suite covers input decoding, profile detection, FFB packet translations, PIO/DMA source invariants and descriptor construction.

### Known limitations retained

- Precision Pro cold-start detection remains a known issue requiring further physical verification; the runtime reader selection must not be changed casually.
- FreeStyle Pro is recognized as unsupported and remains detached.
- The 33-sample/one-bit Wheel format is recognized but is not enumerated because its dedicated runtime reader is not implemented.
- Three- and four-GamePad physical chains are covered by host tests but have not yet been physically confirmed.
- Hot-swapping a GamePort controller after USB enumeration is not implemented.

### 0.5.0 packaging and USB-name refinement

- Remove adapter photographs and hardware-design assets from the source archive.
- Replace the inaccurate single-upstream lineage statement with attribution to original PicoWinder, PicoWinder FFB PRO, adapt-ffb-joy, Necroware GamePort Adapter, and the Linux kernel SideWinder driver.
- Keep the USB manufacturer string as `Sidewiber` and remove the repeated brand from product strings. Linux should now display names such as `Sidewiber Force Feedback Wheel`, `Sidewiber Force Feedback Pro`, `Sidewiber Precision Pro`, and `Sidewiber GamePad`.
