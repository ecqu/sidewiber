#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()

assert "diagnostic_snapshot_cache[AUTO_DIAG_REPORT_SIZE]" in main
assert "static void diagnostic_publish_snapshot" in main
assert "diagnostic_publish_snapshot(normal_samples, normal_sample_count);" in main
assert "memcpy(snapshot, diagnostic_snapshot_cache, sizeof(snapshot));" in main
# hid_task must no longer rebuild a packet from mutable normal_samples.
hid = main.split("static void hid_task", 1)[1].split("#else\n    uint8_t snapshot[SIDEWIBER_REPORT_SIZE];", 1)[0]
assert "normal_samples" not in hid
assert "raw_packet" not in hid

print("AUTO diagnostic report latching: PASS (status and raw packet share one completed scan)")
