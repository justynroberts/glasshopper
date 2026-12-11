#!/usr/bin/env python3
# MIT License - Copyright (c) fintonlabs.com
"""Puts the built firmware where the website's installer picks it up.

    pio run && python3 tools/release_web.py

Writes docs/firmware/: the four parts and manifest.json with the version from
src/ui.cpp, flash addresses and checksums. The parts stay separate so that an
install leaves the settings and project areas of the flash alone.
"""
import hashlib
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / ".pio/build/jc3248w535"
OUT = ROOT / "docs/firmware"
BOOT_APP0 = Path.home() / ".platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
PARTS = [("bootloader.bin", 0x0, BUILD), ("partitions.bin", 0x8000, BUILD), ("boot_app0.bin", 0xE000, BOOT_APP0.parent),
         ("firmware.bin", 0x10000, BUILD)]


def main():
    version = re.search(r'kVersion = "([^"]+)"', (ROOT / "src/ui.cpp").read_text())[1]
    OUT.mkdir(exist_ok=True)
    parts = []
    for name, address, folder in PARTS:
        data = (folder / name).read_bytes()
        if name == "bootloader.bin":
            assert data[2:4] == b"\x02\x4f", "expected DIO, 80 MHz, 16 MB: the installer writes the header as it is"
        data += b"\xff" * (-len(data) % 4)
        if name == "firmware.bin":
            assert version.encode() in data, "the build is older than src/ui.cpp: run pio run first"
        (OUT / name).write_bytes(data)
        parts.append({"file": name, "address": address, "size": len(data), "md5": hashlib.md5(data).hexdigest()})
    (OUT / "manifest.json").write_text(json.dumps({"version": version, "chip": "ESP32-S3", "flash": "16MB", "parts": parts}, indent=2) + "\n")
    print(f"docs/firmware: {version}, {sum(p['size'] for p in parts) // 1024} KB")


if __name__ == "__main__":
    main()
