# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

**Glasshopper** (working name CYDSynth, which is still the USB device name and the SysEx ID, so DAW setups and the upload tool keep working): firmware for a touch MIDI step sequencer on a **Guition JC3248W535**. The board is an ESP32-S3 N16R8 with a 3.5" 320×480 AXS15231B QSPI panel and built-in touch, in a case, with a single USB-C port. MIDI goes out over USB (class-compliant device) and over Bluetooth LE to a BLE MIDI instrument. Target synth: M-VAVE FM-1 (a USB MIDI device too, so over USB it needs a host in between). User docs are in `README.md` and `docs/`; update them with the UI.

Current state: 16 tracks × 16 patterns, up to 64 steps per track with a per-track rate (1/32–1/4), and a pattern chain for song mode. The project autosaves to internal flash and can be saved to and loaded from the TF card.

## Build / flash

```bash
pio run                                  # build (env jc3248w535)
pio run -t upload                        # flash over USB MIDI, no buttons (see below)
PLATFORMIO_BUILD_FLAGS=-DSELFTEST pio run -t upload   # sends C4 every second, for testing MIDI
.venv/bin/python tools/screenshot.py out.png [view track]  # grab the screen over MIDI (view: 0 pads, 1 notes, 2 velocity, 3 track, 4 song, 5 files, 6 tracks, 7 setup, 8 key, 9 step, 10 tools, 11 tempo panel, 12 automation setup, 13 menu wheel, 14 rename, 15 bluetooth, 16 arp, 17 rhythm library; add 64 to track for the flat theme, 32 for glass)
python3 tools/gen_icons.py <iconify solar icons.json> > src/icons.h   # after changing the icon list
pio test -e native                       # host tests: data model, save format, BLE MIDI packets
python3 tools/release_web.py             # after pio run: copy the build to docs/firmware for the website's installer
.venv/bin/python tools/hwtest.py         # plays the board and checks its MIDI; saves and restores the project via SD slot 16
pio run -e diag -t upload --upload-port /dev/cu.usbmodemXXXX   # USB-Serial/JTAG build with Serial logs, no MIDI
```

The Homebrew `esptool` is broken (dead Python path). Use PlatformIO's bundled one.

## USB: hard-won rules

- **MIDI only, no CDC.** The firmware uses `ARDUINO_USB_MODE=0` (TinyUSB) with `ARDUINO_USB_CDC_ON_BOOT=0`. With CDC + MIDI composite, macOS never read the MIDI IN endpoint (packets queued and then dropped). Opening the CDC port also hung the board, because macOS's DTR/RTS toggling trips the core's reset-to-bootloader sequence. Don't add CDC back. For logs, use the `diag` env.
- **Uploading.** `tools/upload_reset.py` (a PlatformIO pre-script) runs `tools/enter_bootloader.py` from a project `.venv` (created on first use, with python-rtmidi and pyserial). It sends SysEx `F0 7D 'C' 'Y' 'D' 01 F7` to the "CYDSynth" MIDI port, and the firmware calls `usb_persist_restart(RESTART_BOOTLOADER)`. The ROM bootloader then appears as the "USB JTAG/serial debug unit" port, which the script hands to esptool. Find that port by product name, not PID: TinyUSB firmware also reports 0x303A:0x1001.
- **Fallbacks** if the board doesn't answer MIDI: Info (the "i" button) > Update mode on screen, or hold BOOT while plugging in.
- **After flashing, use a watchdog reset** (`board_upload.after_reset = watchdog-reset`). With esptool's default RTS hard reset, the OTG firmware hung mid-enumeration (a frozen screen, and the device listed with no interfaces) until the board was power-cycled.
- USB product and manufacturer names come from the `USB_PRODUCT` / `USB_MANUFACTURER` build flags.

## Architecture

- `src/board.h`: the pin map and screen rotation. The display pins come from GFX Library for Arduino's JC3248W535 device config. Touch is I2C SDA 4, SCL 8, address 0x3B.
- `src/display.*`: GFX Library for Arduino 1.6.5 with our own frame handling. Four full frames live in PSRAM; `flush()` hands the target to a task on core 0 (below the sequencer) and drawing moves on to a free buffer. `FastBus` byte-swaps one chunk while the previous one is on the wire (about 25 ms a frame). It reaches into `Arduino_ESP32QSPI`'s private members, so check it when updating the library. The AXS15231B doesn't handle partial updates reliably: always send whole frames. `shown()` is the last frame sent, and is what the screenshot hook reads. The push task must keep its `vTaskDelay(1)`, or core 0's idle watchdog resets the board.
- `src/touch.*`: reads the AXS15231B's built-in touch with an 11-byte command (`B5 AB A5 5A 00 00 00 08 ...`) and an 8-byte report, then maps native portrait coordinates to the rotated screen. Rotation 1 (landscape) is confirmed on the hardware.
- `src/midi_out.h`: the transport-agnostic `MidiOut` interface (`send`, `poll`, `stats`, plus helpers). The sequencer must only talk to this interface. `UsbMidiOut` (`midi_usb.cpp`) is the transport today; USB host, BLE and TRS can be added as further implementations. `NullMidiOut` (`midi_null.cpp`) logs to Serial in the `diag` build.
- `src/pattern.*`: the data model. A `Project` holds 16 `TrackConfig`s (name, type, channel, note, mute, program; shared by every pattern), 16 `PatternData`s (per track: length 1–64, rate, 64 steps) and the chain. Every step carries its own note; drum tracks keep all their step notes on `TrackConfig::note`. The structure is shared between cores with byte-sized fields and no locks. Automation is two lanes per track per pattern (`PatternAuto`, value + 1 per step, 0 = no point), next to `patterns` in `Project`: copy, clear or undo a pattern with both (`PatternCopy`, `grab`, `put`, `clearPattern`). Chord tracks keep notes 2 to 4 of each step in `Project::chords`: go through `stepNotes`, `addNote`, `removeNote` and `transposeStep`, not `Step::note`. `Project` is ~147 KB and lives in PSRAM. Fields added after v4 go at the end of `Project` (zero = default, take bytes from `reserved`), so older, shorter saves still load; `kProjectMinSize` is the v4 size.
- `src/sequencer.*`: an esp_timer at 96 PPQN wakes a task pinned to core 0, which is the only regular sender of MIDI: notes and scheduled note-offs, clock at 24 PPQN, Start/Stop, program changes (sent on Play and on request) and UI previews, which arrive through a queue. It also reads MIDI input (`MidiOut::poll`, on this task so clock timing doesn't wait for the UI). With `clockExt`, incoming F8 drives the engine (4 engine ticks each) and FA/FB/FC start, continue and stop; otherwise it sends clock and Start/Stop unless `clockOutOff`. Each track steps at its own rate; swing delays every odd step. A pattern lasts as long as its longest track; at its end, song mode moves along the chain and loop mode switches to a queued pattern.
- `src/storage.*`: the project goes to LittleFS two seconds after the last edit when stopped. Never write internal flash while playing: it stalls both cores. While playing, a background task saves a copy to the TF card instead (`auto0.cyd`/`auto1.cyd` in turn); at boot the highest revision wins.
- `src/project_file.*`, `src/codec.*`: the file format shared by flash and card: header (`CYD5`, revision, device, sizes, CRC), then the packed `Project`. Unpacked v4 files still load.
- `src/midi_ble.*`, `src/ble_midi_codec.h`: BLE MIDI as central (NimBLE) on its own task on core 1. `UsbAndBleOut` in `main.cpp` sends to both and merges incoming notes and clock.
- `src/groove.*`: the arp and the rhythm library, pure logic with host tests. Rhythms are strings, one character per slot; the key is in `groove.h`. Ids are saved in projects: add to a group's end, never reorder. Settings are a `Groove` per track per pattern (`Project::grooves`). In `sequencer.cpp`, a step that is on sets the held chord (`s_player`), and `advancePlayer()` plays it on every tick. A `Player` is kept even while the arp is off, so that switching it on joins in at once.
- Recording: `seq::record()`; `onNote` in `sequencer.cpp` writes to the project from core 0 and bumps `recorded()`, which the UI turns into a redraw and a save.
- `src/sdcard.*`: the TF card on SPI3 (CS 10, MOSI 11, SCK 12, MISO 13; confirmed on hardware). Files are `/cydsynth/p01.cyd`…`p16.cyd`. Used from two tasks, so every function takes the lock.
- `src/gfx.*`: compositing on the canvas framebuffer: the backdrop, glass panels, antialiased circles/arcs and tinted icon masks. The canvas is at rotation 1, so screen (x, y) is `fb[x*320 + 319-y]`.
- `src/icons.h`: generated Solar alpha masks. Don't edit by hand.
- `src/ui.cpp`: the top bar (play, tempo, track, menu), the menu wheel and the views (pads, notes, velocity/automation, track, song, files, tracks, info and the editors), with all touch handling. Don't name a helper `sq`: Arduino.h defines it as a macro. Redraws are full-frame, on change or on each playhead step.
- `src/main.cpp`: setup, plus the loop on core 1: MIDI input, UI, NVS autosave and the SysEx test hooks.
- The MIDI writes in `midi_usb.cpp` are serialised by a mutex, so the screenshot SysEx stream is never split by note messages. Hosts treat a split SysEx as corrupted.

## SysEx commands (F0 7D 'C' 'Y' 'D' <cmd> … F7)

`01` reboots to the bootloader, `02` sends a screenshot (one message per column), `04 <view> <track>` switches the UI, `05` replies with a MIDI-in report (`tools/midi_report.py`), and `07 <x lo> <x hi> <y lo> <y hi> <down>` injects a touch (`tools/touch.py X Y`). With 04 and 07 together, a script can drive the UI and listen for the MIDI it sends. Details are in `src/midi_out.h`.

## Web installer

`docs/site/flash.js` installs `docs/firmware/` over Web Serial with a self-hosted esptool-js. It writes the four parts separately, so NVS and LittleFS (the project) survive, then resets through the RTC watchdog by register writes, because of the USB rule above. Run `tools/release_web.py` after a version bump, or the site keeps offering the old build. The board can be sent to update mode from the page over Web MIDI (SysEx 01).

## Automation

A lane sends a control change at each step that has a point; a smooth lane (the default) also sends the values in between, worked out every second engine tick. Lane defaults are CC 74 and CC 71; `Project::autoCc` holds the per-track choice plus the "stepped" bit. No published CC list was found for the FM-1, so don't assume it answers to CC 74.

## UI rules

- Navigation: one menu key opens a 12-item wheel (`V_MENU`, `kMenuTable`, `menuChoose`). Tap an item, or slide from the key and let go; the hub names what letting go will do. New pages go on the wheel, not in the top bar.

- Touch targets: at least about 55×50 px. Knob rows answer anywhere in their column; strips of small cells are display-only. Hold (450 ms) opens detail editors, and the hold shows a filling bar.
- A tap must never change a value by itself. Tapping a knob opens the value panel (`V_VALUE`: -1/+1 and larger steps, hold to repeat, reset, done); only a drag of more than 14 px changes it in place. Tempo always opens the panel, so a finger that slides off it can't reach another control.
- Touch is read by its own task (`touch.cpp`, every 8 ms) and queued as timestamped Down/Move/Up events; the UI handles them at the time they happened (`s_evT`, never `millis()`). A full redraw takes 100-145 ms, so polling touch from the UI loop loses taps and turns short taps into holds. The task counts a lift only after 30 ms and two empty reads, because the panel drops single reads. Touches are ignored for 250 ms after the value panel opens or closes.
- Redraw cost is about 18 ms backdrop copy and 20-50 ms drawing on core 1, with the 25 ms push overlapping on core 0 (SysEx 05 reports it). Draw in memory order (columns outside, rows inside), and only redraw on playhead steps in views that show the playhead.
- Motion: `draw()` starts a transition by itself when the view, track or pattern changes (iris from the finger) or the page does (slide). Other effects use `progress(startedAt, ms)`. Keep each under 300 ms, let a touch cut it short (`finishTransition`), add it to `animating()`, and respect `motion()`, the switch in setup. SysEx `08 <percent>` holds every animation at that point for screenshots; 127 lets them run.
- Call `seq::setBpm` only when the tempo really changes: it restarts the engine timer.
- Big edits (clear, paste, random, euclid, shift, double) call `snapshot()` first and confirm with a `toast()`. Painting and knobs call `keep()`, which takes one snapshot per touch. Undo holds 40 patterns in PSRAM.
- The glass backdrop's shape is worked out once (`buildShape`) and tinted per track. Don't put per-pixel float work back in `renderBackground`: it froze the UI for 1.8 s on every track change. SysEx 05 reports the longest UI and save stalls.
- `Step::flags` packs on, repeats and chance; use the helpers in `pattern.h`, never the raw byte.

Follow `DESIGN.md` (glass instrument: per-track colour, Solar icons, Spleen type). After any UI change, capture every view with `tools/screenshot.py` and look at them before calling it done. The setup page with the FintonLabs credit and the Solar CC BY credit must stay reachable from every screen.
