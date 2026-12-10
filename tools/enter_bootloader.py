#!/usr/bin/env python3
"""Reboot a running CYDSynth into its ROM bootloader over USB MIDI.

Sends the SysEx F0 7D 'C' 'Y' 'D' 01 F7 to the "CYDSynth" MIDI port, then waits
for the USB-Serial/JTAG port the bootloader exposes and prints its path.
Exit status 0 with a port printed; 1 if no port appeared.
Needs python-rtmidi and pyserial (tools/upload_reset.py sets up .venv for this).
"""
import sys
import time

import rtmidi
from serial.tools import list_ports

ESPRESSIF_VID = 0x303A
SYSEX = [0xF0, 0x7D, ord("C"), ord("Y"), ord("D"), 0x01, 0xF7]


def bootloader_port():
    for p in list_ports.comports():
        # The ROM bootloader shows up as the built-in USB-Serial/JTAG unit. The
        # PID alone is not enough: TinyUSB firmware reuses 0x1001.
        if p.vid == ESPRESSIF_VID and "JTAG" in (p.product or p.description or ""):
            return p.device
    return None


def main():
    port = bootloader_port()
    if port:
        print(port)
        return 0

    out = rtmidi.MidiOut()
    names = out.get_ports()
    match = [i for i, n in enumerate(names) if "CYDSynth" in n]
    if not match:
        print("CYDSynth MIDI port not found and no bootloader port present", file=sys.stderr)
        return 1
    out.open_port(match[0])
    out.send_message(SYSEX)
    time.sleep(0.2)
    out.close_port()

    deadline = time.time() + 10
    while time.time() < deadline:
        port = bootloader_port()
        if port:
            time.sleep(0.5)  # let the port settle before esptool opens it
            print(port)
            return 0
        time.sleep(0.2)
    print("bootloader port did not appear", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
