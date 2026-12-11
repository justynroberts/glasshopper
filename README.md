# Glasshopper

A 16-track touch MIDI sequencer that runs on a cheap 3.5" ESP32-S3 screen. Plug it into a computer and it is a MIDI device; there is nothing to install. It makes no sound itself: it plays your DAW or synth.

![The menu opening and picking the notes page](docs/images/menu.gif)

| | |
|---|---|
| ![Pads](docs/images/pads.png) | ![Chords](docs/images/chords.png) |
| Pads: tap steps on, hold one to edit it | Notes: up to four per step, kept in key if you like |
| ![Automation](docs/images/automation.png) | ![Tracks](docs/images/tracks.png) |
| Automation: draw a filter sweep with a finger | Tracks: select, mute, solo, rename |

Every picture here was captured from the board itself.

## What it does

- 16 tracks (drum, lead or chord), 16 patterns, and a song mode that chains them
- Up to 64 steps per track; each track has its own length and speed, from 1/32 to 1/4
- Per step: note, velocity, length, chance and repeats
- An arpeggiator with eight note orders, and 96 rhythm patterns and riffs for chords and single notes
- Two automation lanes per track, sent as control changes, smooth or stepped
- Swing, euclidean rhythms, random, shift and double
- Records notes from a MIDI keyboard
- Sends MIDI clock, or follows it
- 40 steps of undo, and redo
- Saves by itself, plus 16 project slots on a TF card
- MIDI over USB, and over Bluetooth to a BLE MIDI instrument

In the [hardware test](tools/hwtest.py), sixteenth notes at 137 bpm land within 0.3 ms of each other.

## What you need

- A **Guition JC3248W535** board, sold as a "3.5 inch ESP32-S3 capacitive touch" display. Details and pins: [docs/device.md](docs/device.md)
- A USB-C data cable
- Something to play: a DAW, or a synth that takes USB or BLE MIDI
- Optional: a TF (microSD) card, for project files and for saving while playing

## Install

**From the browser:** open [the website](https://justynroberts.github.io/glasshopper/#install) in Chrome or Edge on a computer, plug the board in while holding **BOOT**, and press Install. Updating this way keeps your songs.

**From source,** with [PlatformIO](https://platformio.org/install/cli):

```bash
git clone https://github.com/justynroberts/glasshopper.git
cd glasshopper
pio run -t upload
```

The first time, hold **BOOT** while plugging the board in, then run the upload. After that no buttons are needed: the upload restarts the board over MIDI.

The board then shows up as a MIDI device called **CYDSynth**, the project's first name. It stays that way so existing DAW setups keep working.

## First sounds

1. In your DAW, turn on the CYDSynth input and put a drum kit on a track that listens to channel 10.
2. Tap play, top left. The first pattern has a beat in it.
3. Tap the track name to pick another track, and the key at top right for everything else.

The [user guide](docs/guide.md) covers every page, plus Ableton Live and Bluetooth setup.

## Status

| | |
|---|---|
| USB MIDI, timing, chords, recording, saving | Checked on hardware by the test script |
| Arpeggiator and rhythms | Checked on hardware by the test script |
| Bluetooth MIDI | New. The radio and search run without upsetting the timing, but it has not been tried with a real instrument yet |
| Following a DAW's clock | Works with a test clock; not confirmed with Ableton Live |
| Other boards | Not supported |

## Development

```bash
pio run                              # build
pio test -e native                   # data model, save format and BLE packet tests, on your computer
.venv/bin/python tools/hwtest.py     # plays a connected board and checks the MIDI it sends
.venv/bin/python tools/screenshot.py out.png
python3 tools/release_web.py         # put the build where the website installs it from
```

The first upload creates `.venv`. [CLAUDE.md](CLAUDE.md) describes the architecture and the traps of this board; [DESIGN.md](DESIGN.md) covers the interface.

## Licence

[MIT](LICENSE), made by [FintonLabs](https://fintonlabs.com). Icons: [Solar](https://github.com/480-Design/Solar-Icon-Set) by 480 Design, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Built on GFX Library for Arduino, U8g2 and NimBLE-Arduino, which have their own licences. The website installs with Espressif's [esptool-js](https://github.com/espressif/esptool-js) (Apache 2.0).
