#pragma once
#include "midi_out.h"
#include "pattern.h"

// Touch UI: a top bar (play, tempo, track chip, view tabs) above one
// full-screen view: 4x4 step pads, notes grid, velocity, track settings,
// song (patterns and chain), SD files, the 16-track grid or info. Runs on core 1 only.
namespace ui {

void begin(Project *project, MidiOut *out);
void update();  // poll touch and redraw when something changed
void show(uint8_t view, uint8_t track);
void injectTouch(int16_t x, int16_t y, bool down);  // test hook: SysEx 07  // test hook: 0 pads, 1 notes, 2 velocity, 3 track, 4 song, 5 files, 6 tracks, 7 setup/info, 8 key picker

}  // namespace ui
