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
    "$ROOT/input_filter.c" \
    "$ROOT/tests/test_input_filter_range.c" \
    -o "$BUILD/test_input_filter_range"
"$BUILD/test_input_filter_range"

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

"$CC" $CFLAGS \
    "$ROOT/ffb_midi.c" \
    "$ROOT/tests/test_ffb_midi_checksum.c" \
    -o "$BUILD/test_ffb_midi_checksum"

"$CC" -std=c11 -Wall -Wextra -Werror -pedantic -I"$ROOT" -I"$ROOT/tests/stubs" \
    "$ROOT/ffb_transport.c" \
    "$ROOT/tests/test_ffb_transport_discard.c" \
    -o "$BUILD/test_ffb_transport_discard"

"$CC" -std=c11 -Wall -Wextra -Werror -pedantic -I"$ROOT" -I"$ROOT/tests/stubs" \
    "$ROOT/ffb_transport.c" \
    "$ROOT/tests/test_ffb_transport_coalesce.c" \
    -o "$BUILD/test_ffb_transport_coalesce"
"$BUILD/test_ffb_transport_coalesce"
"$BUILD/test_ffb_transport_discard"
"$BUILD/test_ffb_midi_checksum"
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

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/ffb_backend.c" \
    "$ROOT/ffb_wheel_backend.c" \
    "$ROOT/ffb_engine.c" \
    "$ROOT/ffb_midi.c" \
    "$ROOT/tests/test_wheel_device_control.c" \
    -o "$BUILD/test_wheel_device_control"
"$BUILD/test_wheel_device_control"

"$CC" $CFLAGS -DSIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE=1 \
    "$ROOT/device_profile.c" \
    "$ROOT/ffb_backend.c" \
    "$ROOT/ffb_wheel_backend.c" \
    "$ROOT/ffb_engine.c" \
    "$ROOT/ffb_midi.c" \
    "$ROOT/tests/test_wheel_envelope_experimental.c" \
    -o "$BUILD/test_wheel_envelope_experimental"
"$BUILD/test_wheel_envelope_experimental"

"$CC" $CFLAGS -DSIDEWIBER_DEBUG_SERIAL=1 \
    "$ROOT/device_profile.c" \
    "$ROOT/ffb_backend.c" \
    "$ROOT/ffb_wheel_backend.c" \
    "$ROOT/ffb_engine.c" \
    "$ROOT/ffb_midi.c" \
    "$ROOT/tests/test_wheel_debug_f1.c" \
    -o "$BUILD/test_wheel_debug_f1"
"$BUILD/test_wheel_debug_f1"

python3 "$ROOT/tests/test_probe_sample_phase_diag.py"
python3 "$ROOT/tests/test_diag_snapshot_latching.py"
python3 "$ROOT/tests/test_rising_edge_runtime_readers.py"

python3 "$ROOT/tests/test_gamepad_cdc_discovery.py"
python3 "$ROOT/tests/test_gamepad_hid_enumeration.py"
python3 "$ROOT/tests/test_serial_descriptor_build_guard.py"

python3 "$ROOT/tests/test_sidewiber_identity.py"
python3 "$ROOT/tests/test_watchdog_wiring.py"
"$CC" $CFLAGS "$ROOT/tests/test_debug_text.c" -o "$BUILD/test_debug_text"
"$BUILD/test_debug_text"

"$CC" $CFLAGS "$ROOT/tests/test_link_timing.c" -o "$BUILD/test_link_timing"
"$BUILD/test_link_timing"

python3 "$ROOT/tests/test_disconnect_wiring.py"
python3 "$ROOT/tests/test_ffp_parity_trust.py"

"$CC" $CFLAGS "$ROOT/tests/test_retrigger_gap.c" -o "$BUILD/test_retrigger_gap"
"$BUILD/test_retrigger_gap"
python3 "$ROOT/tests/test_retrigger_wiring.py"

for hat in 1 0; do
  for sel in 1 0; do
    "$CC" $CFLAGS -DSIDEWIBER_GAMEPAD_DPAD_HAT=$hat -DSIDEWIBER_GAMEPAD_BUTTON10_SELECT=$sel \
        "$ROOT/device_profile.c" \
        "$ROOT/input_filter.c" \
        "$ROOT/tests/test_gamepad_snapshot.c" \
        -o "$BUILD/test_gamepad_snapshot_${hat}_$sel"
    "$BUILD/test_gamepad_snapshot_${hat}_$sel"
  done
done

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/input_device.c" \
    "$ROOT/input_filter.c" \
    "$ROOT/sidewinder_detect.c" \
    "$ROOT/tests/test_logged_gamepad_packet.c" \
    -o "$BUILD/test_logged_gamepad_packet"
"$BUILD/test_logged_gamepad_packet"

"$CC" $CFLAGS \
    "$ROOT/device_profile.c" \
    "$ROOT/input_device.c" \
    "$ROOT/input_filter.c" \
    "$ROOT/sidewinder_detect.c" \
    "$ROOT/tests/test_gamepad_chains.c" \
    -o "$BUILD/test_gamepad_chains"
"$BUILD/test_gamepad_chains"
