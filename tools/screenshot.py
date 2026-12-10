#!/usr/bin/env python3
"""Grab the CYDSynth screen over USB MIDI and save it as a PNG.

  .venv/bin/python tools/screenshot.py out.png [mode track]

mode/track optionally switch the UI first (0 steps, 1 notes, 2 velocity,
3 track, 4 info; track 0-7).

Sends SysEx F0 7D 'C' 'Y' 'D' 02 F7; the board replies with one SysEx per
screen column (see src/midi_out.h).
"""
import struct
import sys
import time
import zlib

import rtmidi

W, H = 480, 320
HEADER = [0xF0, 0x7D, ord("C"), ord("Y"), ord("D")]


def write_png(path, rows):
    def chunk(kind, data):
        c = struct.pack(">I", len(data)) + kind + data
        return c + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def main():
    out_path = sys.argv[1] if len(sys.argv) > 1 else "screenshot.png"
    mi, mo = rtmidi.MidiIn(), rtmidi.MidiOut()
    mi.ignore_types(sysex=False, timing=True, active_sense=True)
    port = [i for i, n in enumerate(mi.get_ports()) if "CYDSynth" in n]
    oport = [i for i, n in enumerate(mo.get_ports()) if "CYDSynth" in n]
    if not port or not oport:
        sys.exit("CYDSynth MIDI port not found")
    mi.open_port(port[0])
    mo.open_port(oport[0])
    time.sleep(0.1)
    if len(sys.argv) > 3:
        mo.send_message(HEADER + [0x04, int(sys.argv[2]), int(sys.argv[3]), 0xF7])
        time.sleep(0.3)
    mo.send_message(HEADER + [0x02, 0xF7])

    rows = [bytearray(W * 3) for _ in range(H)]
    seen, buf = set(), []
    deadline = time.time() + 15
    while len(seen) < W and time.time() < deadline:
        msg = mi.get_message()
        if not msg:
            time.sleep(0.001)
            continue
        data = msg[0]
        # CoreMIDI may split long SysEx; reassemble until F7.
        if data[0] == 0xF0:
            buf = list(data)
        else:
            buf.extend(data)
        if buf[-1] != 0xF7:
            continue
        if buf[:5] == HEADER and buf[5] == 0x03:
            x = buf[6] | (buf[7] << 7)
            px = buf[8:-1]
            for y in range(min(H, len(px) // 3)):
                p = px[3 * y] | (px[3 * y + 1] << 7) | (px[3 * y + 2] << 14)
                r, g, b = (p >> 11) & 31, (p >> 5) & 63, p & 31
                rows[y][3 * x:3 * x + 3] = bytes(((r * 527 + 23) >> 6, (g * 259 + 33) >> 6, (b * 527 + 23) >> 6))
            seen.add(x)
        buf = []
    write_png(out_path, rows)
    print(f"{out_path}: {len(seen)}/{W} columns")


if __name__ == "__main__":
    main()
