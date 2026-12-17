# Prebuilt firmware

UF2 files for the RP2040 (hold BOOTSEL while plugging in, copy the file to the drive).
Built from the matching `rp2040-firmware` tree, see `rp2040-firmware/README.md` and `CHANGELOG.md`.

| File | Contents |
|---|---|
| `sidewiber-0.5.7-AUTO.uf2` | Normal build, automatic device detection, default retrigger gaps (FFP/FFW/GamePad 700 us, Precision Pro 1700 us) |
| `sidewiber-0.5.7-AUTO-DEBUG-SERIAL.uf2` | Same plus a USB serial port with the STAT line, see `rp2040-firmware/docs/DEBUG_SERIAL.md` |
