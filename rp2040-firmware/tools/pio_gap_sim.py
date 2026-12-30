#!/usr/bin/env python3
"""Cycle-level check of the 0.5.7 PIO readers, without hardware.

Runs the *assembled* programs from a finished cmake build (the generated
*.pio.h files) against a fake SideWinder (waits for the trigger pulse, sends a
burst of clock edges, ignores triggers while busy) and a fake CPU (handles the
packet IRQ after a configurable latency, then clears it).

For every reader and several gap settings it checks:
  * words per packet in the RX FIFO (FFP/Wheel 2; PP/GamePad one per clock)
  * idle time from the packet's final clock edge to the next trigger is at
    least the requested gap, and no more than one loop iteration plus a few
    fixed PIO cycles above it
  * a slow CPU delays the next trigger instead of losing or merging packets

Usage:  tools/pio_gap_sim.py <cmake build dir>
"""
import re
import sys
from pathlib import Path

MASK = 0xFFFFFFFF

def sw_gap_count(gap_us, pio_hz):          # mirror of retrigger_gap.h
    cycles = gap_us * pio_hz // 1_000_000
    it = max(1, (cycles + 8) // 9)
    return it - 1

def load(build, header, name):
    h = (Path(build) / header).read_text()
    m = re.search(rf"{name}_program_instructions\[\] = \{{(.*?)\}};", h, re.S)
    words = [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{4})", m.group(1))]
    wt = int(re.search(rf"#define {name}_wrap_target (\d+)", h).group(1))
    wr = int(re.search(rf"#define {name}_wrap (\d+)", h).group(1))
    return words, wt, wr

class Sim:
    def __init__(self, prog, wt, wr, tx, autopush, cpu, n_clocks, period_us,
                 cpu_latency_us, dma):
        self.p, self.wt, self.wr = prog, wt, wr
        self.tx = list(tx); self.autopush = autopush; self.cpu = cpu; self.dma = dma
        self.pc = self.x = self.y = self.osr = self.isr = self.isr_n = 0
        self.delay = 0; self.t = 0; self.trig = 0; self.irq0 = 0
        self.irq_wait = False
        self.rx = []; self.drained = 0
        self.n_clocks = n_clocks; self.half = int(period_us * cpu / 2)
        self.edges = []; self.clk = 1; self.busy_until = 0
        self.cpu_lat = int(cpu_latency_us * cpu); self.cpu_at = None
        self.trig_rises = []; self.last_rising = []; self.pkt_words = []
        self.irq_flags = {}; self.total_pushed = 0; self.rises_done = 0
        self.burst_end = 0; self.burst_active = False; self.kick_edges = []
        self.id_len = 0; self.osr_bits = 0

    def set_trig(self, v):
        if v == self.trig:
            return
        self.trig = v
        if v:
            self.trig_rises.append(self.t)
            if self.burst_active and self.id_len:   # second trigger inside a packet: ID follows
                self.kick_edges.append(self.rises_done)
                tt = self.burst_end
                for _ in range(self.id_len):
                    self.edges.append((tt, 0)); tt += self.half
                    self.edges.append((tt, 1)); tt += self.half
                self.burst_end = tt
                self.busy_until = tt + 5 * self.cpu
                self.id_len = 0                      # one kick per burst
        elif self.t >= self.busy_until:            # accepted trigger: send a burst
            tt = self.t + 20 * self.cpu
            for _ in range(self.n_clocks):
                self.edges.append((tt, 0)); tt += self.half
                self.edges.append((tt, 1)); tt += self.half
            self.last_rising.append(tt - self.half)
            self.burst_end = tt
            self.burst_active = True
            self.rises_done = 0
            self.busy_until = tt + 5 * self.cpu

    def push(self):
        if len(self.rx) >= 4:
            return False
        self.rx.append(self.isr); self.isr = 0; self.isr_n = 0
        self.total_pushed += 1
        return True

    def step(self):
        while self.edges and self.edges[0][0] <= self.t:
            lvl = self.edges.pop(0)[1]
            if lvl == 1 and self.clk == 0:
                self.rises_done += 1
            self.clk = lvl
        if self.burst_active and not self.edges:
            self.burst_active = False
        if self.irq0 and self.cpu_at is None:
            self.cpu_at = self.t + self.cpu_lat
        if self.cpu_at is not None and self.t >= self.cpu_at:
            self.pkt_words.append(len(self.rx) + self.drained)
            self.rx.clear(); self.drained = 0; self.irq0 = 0; self.cpu_at = None
        if self.dma and self.rx:
            self.drained += len(self.rx); self.rx.clear()
        self.t += 1
        if self.delay:
            self.delay -= 1
            return
        w = self.p[self.pc]; op = w >> 13; d = (w >> 8) & 31
        nxt = self.pc + 1; adv = True; jumped = False
        if op == 0:                                  # JMP
            cond = (w >> 5) & 7; take = False
            if cond == 0: take = True
            elif cond == 1: take = self.x == 0
            elif cond == 3: take = self.y == 0
            elif cond == 2: take = self.x != 0; self.x = (self.x - 1) & MASK
            elif cond == 4: take = self.y != 0; self.y = (self.y - 1) & MASK
            else: raise NotImplementedError(f"jmp cond {cond}")
            if take: nxt = w & 31; jumped = True
        elif op == 1:                                # WAIT
            pol = (w >> 7) & 1; src = (w >> 5) & 3
            if src == 0: adv = (self.clk == pol)
            elif src == 2: adv = (self.irq0 == pol)
            else: raise NotImplementedError("wait src")
        elif op == 2:                                # IN pins, n
            n = (w & 31) or 32
            self.isr_n += n
            if self.autopush and self.isr_n >= self.autopush and not self.push():
                adv = False; self.isr_n -= n
        elif op == 4:                                # PUSH / PULL
            if (w >> 7) & 1:
                if self.tx: self.osr = self.tx.pop(0)
                else: adv = False
            elif not self.push():
                adv = False
        elif op == 3:                                # OUT x/y, n (shift right)
            dst = (w >> 5) & 7; n = (w & 31) or 32
            val = self.osr & ((1 << n) - 1)
            self.osr >>= n
            if dst == 1: self.x = val
            elif dst == 2: self.y = val
            elif dst == 3: pass
            else: raise NotImplementedError(f"out dst {dst}")
        elif op == 5:                                # MOV
            dst = (w >> 5) & 7; src = w & 7
            val = {1: self.x, 2: self.y, 3: 0, 7: self.osr}[src]
            if dst == 1: self.x = val
            elif dst == 2: self.y = val
            elif dst == 6: self.isr = val; self.isr_n = 0
            else: raise NotImplementedError(f"mov dst {dst}")
        elif op == 6:                                # IRQ
            wait = (w >> 5) & 1
            idx = w & 7
            if idx != 0:
                self.irq_flags[idx] = self.irq_flags.get(idx, 0) + 1
            elif self.irq_wait:
                if self.irq0 == 0: self.irq_wait = False
                else: adv = False
            else:
                self.irq0 = 1
                if wait: self.irq_wait = True; adv = False
        elif op == 7:                                # SET
            dst = (w >> 5) & 7; v = w & 31
            if dst == 0: self.set_trig(v & 1)
            elif dst == 1: self.x = v
            elif dst == 2: self.y = v
        else:
            raise NotImplementedError(f"opcode {op}")
        if adv:
            self.delay = d
            if self.pc == self.wr and not jumped: nxt = self.wt   # a taken jmp beats the wrap
            self.pc = nxt

def run_case(build, header, name, label, cpu, n_clocks, autopush, dma, words_per_pkt,
             tx_fn, gap_us, lat_us):
    prog, wt, wr = load(build, header, name)
    s = Sim(prog, wt, wr, tx_fn(sw_gap_count(gap_us, cpu * 1_000_000)), autopush, cpu,
            n_clocks, 8, lat_us, dma)
    for _ in range(80_000 * cpu):
        s.step()
    assert len(s.trig_rises) >= 5, f"{label}: only {len(s.trig_rises)} packets"
    full = s.pkt_words[:-1]
    assert full and all(w == words_per_pkt for w in full), (label, sorted(set(full)))
    idle = [(s.trig_rises[i] - s.last_rising[i - 1]) / cpu for i in range(1, len(s.trig_rises))]
    lo, hi = min(idle), max(idle)
    period = (s.trig_rises[-1] - s.trig_rises[0]) / (len(s.trig_rises) - 1) / cpu
    print(f"  {label:<22} gap {gap_us:>5} us  cpu {lat_us:>5} us  idle {lo:8.1f}..{hi:8.1f} us"
          f"  period {period:8.1f} us = {1e6 / period:6.0f} Hz")
    assert lo >= gap_us, f"{label}: idle {lo} us is below the requested {gap_us} us"
    if lat_us < gap_us:
        assert hi <= gap_us + (9 + 12) / cpu, f"{label}: idle {hi} us too long for gap {gap_us}"
    else:
        assert hi >= lat_us, f"{label}: next trigger did not wait for the slow CPU"
    return period

def all_rises(n):                               # every kick position 1 .. n-4 (gamepad_kick.h)
    return list(range(1, n - 3))

def run_id_probe(build, n, rise, id_len=16):
    """The ID-mode probe: second trigger after rise+1 rising edges, normal-packet
    tail skipped, then exactly id_len ID samples stored."""
    prog, wt, wr = load(build, "sidewinder_probe.pio.h", "sidewinder_probe")
    tail_skip = n - (rise + 2 + 1)
    timing = rise | ((tail_skip - 1) << 8)
    s = Sim(prog, wt, wr, [1, timing], 0, 2, n, 8, 20, True)
    s.id_len = id_len
    for _ in range(40_000 * 2):
        s.step()
    assert s.irq_flags.get(3, 0) >= 1, f"n={n} rise={rise}: clock-ready IRQ 3 missing"
    assert s.irq_flags.get(2, 0) >= 1, f"n={n} rise={rise}: second-trigger IRQ 2 missing"
    assert s.irq_flags.get(5, 0) >= 1, f"n={n} rise={rise}: ID-start IRQ 5 missing"
    assert s.kick_edges and s.kick_edges[0] == rise + 1, \
        f"n={n} rise={rise}: kick after {s.kick_edges} rising edges, wanted {rise + 1}"
    assert s.total_pushed == id_len, f"n={n} rise={rise}: stored {s.total_pushed} ID samples, wanted {id_len}"
    print(f"  ID probe n={n:>2} rise={rise:>2} (kick after edge {s.kick_edges[0]:>2}): "
          f"IRQ3/2/5 fired, {s.total_pushed} ID samples stored")

def main(build):
    gap_word = lambda g: [g]
    gp_word = lambda n: (lambda g: [n - 1, g])
    cases = [
        ("read_joystick.pio.h", "read_joystick", "FFP low-phase", 1, 16, 24, False, 2, gap_word),
        ("read_joystick_rising.pio.h", "read_joystick_rising", "FFP rising", 1, 16, 24, False, 2, gap_word),
        ("read_wheel.pio.h", "read_wheel", "Wheel low-phase", 1, 11, 24, False, 2, gap_word),
        ("read_wheel_rising.pio.h", "read_wheel_rising", "Wheel rising", 1, 11, 24, False, 2, gap_word),
        ("read_extra_controllers.pio.h", "read_precision_3bit", "Precision Pro 16x3", 2, 16, 0, True, 16, gap_word),
        ("read_extra_controllers.pio.h", "read_gamepad", "GamePad x1", 1, 5, 0, True, 5, gp_word(5)),
        ("read_extra_controllers.pio.h", "read_gamepad", "GamePad x4 chain", 1, 20, 0, True, 20, gp_word(20)),
        ("read_extra_controllers.pio.h", "read_gamepad_1bit", "GamePad 1-bit x1", 1, 15, 0, True, 15, gp_word(15)),
        ("read_extra_controllers.pio.h", "read_gamepad_1bit", "GamePad 1-bit x2", 1, 30, 0, True, 30, gp_word(30)),
        ("read_extra_controllers.pio.h", "read_gamepad", "GamePad x3 chain", 1, 15, 0, True, 15, gp_word(15)),
        ("read_extra_controllers.pio.h", "read_gamepad_1bit", "GamePad 1-bit x3", 1, 45, 0, True, 45, gp_word(45)),
        ("read_extra_controllers.pio.h", "read_gamepad_1bit", "GamePad 1-bit x4", 1, 60, 0, True, 60, gp_word(60)),
    ]
    for header, name, label, cpu, n, ap, dma, wpp, txf in cases:
        for gap in (300, 1000, 2100):
            for lat in (20, 3000):
                run_case(build, header, name, label, cpu, n, ap, dma, wpp, txf, gap, lat)
    for n in (15, 30):
        for rise in all_rises(n):
            run_id_probe(build, n, rise)
    print("PIO retrigger gap and ID-probe simulation: PASS")

if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
