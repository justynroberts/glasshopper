#!/usr/bin/env python3
"""Forward MIDI from the CYDSynth port to another port (e.g. a USB synth on the Mac).

    bridge.py                 list ports
    bridge.py "USB Composite" forward to the first output whose name contains this

Notes, CCs, program changes, clock and Start/Stop go through; the board's own
SysEx (screenshots, test replies) is dropped.
"""
import sys
import time

import rtmidi

inp, out = rtmidi.MidiIn(), rtmidi.MidiOut()
if len(sys.argv) < 2:
    print("inputs: ", inp.get_ports())
    print("outputs:", out.get_ports())
    sys.exit(0)
src = next(i for i, p in enumerate(inp.get_ports()) if "CYDSynth" in p)
dst = next(i for i, p in enumerate(out.get_ports()) if sys.argv[1].lower() in p.lower())
inp.ignore_types(sysex=True, timing=False, active_sense=True)
inp.open_port(src)
out.open_port(dst)
print(f"CYDSynth -> {out.get_ports()[dst]}  (Ctrl-C to stop)", flush=True)


def forward(event, _):
    out.send_message(event[0])


inp.set_callback(forward)
try:
    while True:
        time.sleep(1)
except KeyboardInterrupt:
    pass
