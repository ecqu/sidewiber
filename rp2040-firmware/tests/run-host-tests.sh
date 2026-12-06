#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$(mktemp -d)"
trap 'rm -rf "$BUILD"' EXIT
CC="${CC:-cc}"
CFLAGS="-std=c11 -Wall -Wextra -Werror -pedantic -Wno-misleading-indentation -I${ROOT}"

for variant in normal shift; do
    EXTRA=()
    if [[ "$variant" == shift ]]; then EXTRA=(-DFIRMWARE_SHIFT); fi
    "$CC" $CFLAGS "${EXTRA[@]}" \
        "$ROOT/device_profile.c" \
        "$ROOT/input_device.c" \
        "$ROOT/input_filter.c" \
        "$ROOT/sidewinder_detect.c" \
        "$ROOT/tests/test_input_device.c" \
        -o "$BUILD/test_input_device_$variant"
    "$BUILD/test_input_device_$variant"
done

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/tests/test_wheel_profile_selection.c" \
    -o "$BUILD/test_wheel_profile_selection"
"$BUILD/test_wheel_profile_selection"

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/sidewinder_detect.c" \
    "$ROOT/tests/test_sidewinder_detect.c" \
    -o "$BUILD/test_sidewinder_detect"
"$BUILD/test_sidewinder_detect"

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/ffb_backend.c" \
    "$ROOT/ffb_wheel_backend.c" \
    "$ROOT/ffb_engine.c" \
    "$ROOT/ffb_midi.c" \
    "$ROOT/tests/test_ffb_backend.c" \
    -o "$BUILD/test_ffb_backend"
"$BUILD/test_ffb_backend"

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/ffb_backend.c" \
    "$ROOT/ffb_wheel_backend.c" \
    "$ROOT/ffb_engine.c" \
    "$ROOT/ffb_midi.c" \
    "$ROOT/tests/test_wheel_ffb_backend.c" \
    -o "$BUILD/test_wheel_ffb_backend"

python3 "$ROOT/tests/test_wheel_hid_descriptor.py"
python3 "$ROOT/tests/test_auto_diagnostic_descriptor.py"
python3 "$ROOT/tests/test_probe_necroware_schedule.py"
python3 "$ROOT/tests/test_probe_necroware_positions.py"
python3 "$ROOT/tests/test_probe_necroware_pio.py"
python3 "$ROOT/tests/test_wheel_bypasses_read_id.py"
python3 "$ROOT/tests/test_extra_controller_paths.py"
"$BUILD/test_wheel_ffb_backend"

python3 "$ROOT/tests/test_probe_sample_phase_diag.py"
python3 "$ROOT/tests/test_diag_snapshot_latching.py"
python3 "$ROOT/tests/test_rising_edge_runtime_readers.py"

python3 "$ROOT/tests/test_gamepad_cdc_discovery.py"
python3 "$ROOT/tests/test_gamepad_hid_enumeration.py"
python3 "$ROOT/tests/test_serial_descriptor_build_guard.py"

python3 "$ROOT/tests/test_sidewiber_identity.py"
