#!/usr/bin/env python3
"""Ask the board what MIDI it has received (SysEx 05) and print the report."""
import time

import rtmidi

out, inp = rtmidi.MidiOut(), rtmidi.MidiIn()
inp.ignore_types(sysex=False)
name = lambda ports: next(i for i, p in enumerate(ports) if "CYDSynth" in p)
out.open_port(name(out.get_ports()))
inp.open_port(name(inp.get_ports()))
out.send_message([0xF0, 0x7D, ord("C"), ord("Y"), ord("D"), 0x05, 0xF7])
end = time.time() + 2
while time.time() < end:
    m = inp.get_message()
    if m and m[0][:6] == [0xF0, 0x7D, 67, 89, 68, 6]:
        print(bytes(m[0][6:-1]).decode())
        break
    time.sleep(0.005)
else:
    print("no reply")
