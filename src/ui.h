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
void freeze(int percent);  // test hook: SysEx 08, hold every animation at this point; -1 = run
uint32_t drawMs();  // duration of the last redraw
uint32_t drawPhase(int i);  // microseconds: 0 backdrop copy, 1 top bar, 2 all drawing, 3 push to the panel

}  // namespace ui
