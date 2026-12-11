# The device: Guition JC3248W535

An ESP32-S3 with a 3.5" touch screen on one board, sold bare or in a plastic case. Glasshopper runs on this board only: the display and touch code is specific to it.

## Hardware

| Part | Detail | Used by Glasshopper |
|---|---|---|
| Chip | ESP32-S3, two cores at 240 MHz (N16R8 module) | Core 0 plays, core 1 draws |
| Memory | 16 MB flash, 8 MB PSRAM | Frame buffers, the project and undo are in PSRAM |
| Screen | 3.5" IPS, 320 × 480, AXS15231B over QSPI | Landscape, 480 × 320 |
| Touch | Capacitive, built into the AXS15231B, I²C | One finger |
| Storage | TF (microSD) slot, SPI | Project files, saving while playing |
| USB | One USB-C port, wired to the ESP32-S3 | USB MIDI, power and updates |
| Radio | Wi-Fi and Bluetooth LE | Bluetooth LE only |
| Buttons | BOOT and RESET | BOOT, for the first install |
| Speaker and battery | Speaker output and a lithium cell charger, according to the sources below | Not used, not tested |

## Pins

| Function | GPIO |
|---|---|
| Screen CS / SCK | 45 / 47 |
| Screen D0, D1, D2, D3 | 21, 48, 40, 39 |
| Backlight | 1 |
| Touch SDA / SCL (address 0x3B) | 4 / 8 |
| TF card CS / MOSI / SCK / MISO | 10 / 11 / 12 / 13 |

All of these are confirmed by the firmware running on a real board. They live in [`src/board.h`](https://github.com/justynroberts/glasshopper/blob/main/src/board.h).

## Things worth knowing

Found the hard way while building this:

- **Send whole frames.** Partial screen updates are not reliable on this panel. A full frame takes about 25 ms.
- **The touch chip drops single readings** in the middle of a touch. A lift only counts after 30 ms without a finger.
- **One USB port.** The board is a USB device here, so it can't plug straight into a synth that is also a USB device. Use a computer in between, or Bluetooth.
- **USB MIDI only, no serial port alongside.** With both, macOS stopped reading the MIDI.
- **After flashing, reset with the watchdog.** A normal reset can leave USB half-started until the board is unplugged.

## Which one to buy

Check that the listing says **JC3248W535** and **ESP32-S3**. Boards that look the same but won't work include the 3.5" ESP32 "Cheap Yellow Display" with a resistive screen, and the Waveshare ESP32-S3-Touch-LCD-3.5.

## Sources

- [done.land: Guition JC3248W535](https://done.land/components/microcontroller/families/esp/esp32/developmentboards/esp32-s3/guitionjc3248w535/)
- [atomic14: Guition JC3248W535](https://www.atomic14.com/esp32/boards/guition-jc3248w535/)
- [Specification PDF, hosted by Spotpear](https://cdn.static.spotpear.com/uploads/picture/learn/ESP32/esp32-s3-touch-3.5/JC3248W535-Specifications-EN.pdf)
