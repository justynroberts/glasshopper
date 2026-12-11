#pragma once
#include "midi_out.h"
#include "pattern.h"

// Touch UI: a top bar (play, tempo, track chip, view tabs) above one
// full-screen view: 4x4 step pads, notes grid, velocity, track settings,
// song (patterns and chain), SD files, the 16-track grid or info. Runs on core 1 only.
namespace ui {

void begin(Project *project, MidiOut *out);
void update();  // poll touch and redraw when something changed
void show(uint8_t view, uint8_t track);  // test hook: SysEx 04, the views in enum order (11 = tempo panel)
void injectTouch(int16_t x, int16_t y, bool down);  // test hook: SysEx 07
uint32_t drawMs();  // duration of the last redraw

}  // namespace ui
