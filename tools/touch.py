#!/usr/bin/env python3
"""Tap the board's screen over MIDI (SysEx 07), for tests.

    touch.py X Y [HOLD_MS]       tap at screen (X, Y); hold for HOLD_MS (default 80)
"""
import sys
import time

import rtmidi


def sysex(x, y, down):
    return [0xF0, 0x7D, ord("C"), ord("Y"), ord("D"), 0x07, x & 0x7F, x >> 7, y & 0x7F, y >> 7, int(down), 0xF7]


def tap(out, x, y, hold_ms=80):
    out.send_message(sysex(x, y, True))
    time.sleep(hold_ms / 1000)
    out.send_message(sysex(x, y, False))
    time.sleep(0.15)


if __name__ == "__main__":
    out = rtmidi.MidiOut()
    out.open_port(next(i for i, p in enumerate(out.get_ports()) if "CYDSynth" in p))
    tap(out, int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]) if len(sys.argv) > 3 else 80)
