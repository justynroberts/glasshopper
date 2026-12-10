#pragma once
#include "midi_out.h"
#include "pattern.h"

// Touch UI: a top bar (play, tempo, track chip, view tabs, info) above one
// full-screen view: 4x4 step pads, notes grid, velocity, track settings,
// SD files, or the 16-track grid. Runs on core 1 only.
namespace ui {

void begin(Pattern *pattern, MidiOut *out);
void update();  // poll touch and redraw when something changed
void show(uint8_t view, uint8_t track);  // test hook: 0 pads, 1 notes, 2 velocity, 3 track, 4 files, 5 tracks, 6 info

}  // namespace ui
