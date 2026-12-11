// MIT License - Copyright (c) fintonlabs.com
//
// CYDSynth: touch MIDI step sequencer for the JC3248W535.
// Core 0 runs the sequencer task (all MIDI output); core 1 runs this loop
// (touch, drawing, MIDI input for the bootloader SysEx, pattern saving).

#include <Arduino.h>

#include "board.h"
#include "display.h"
#include "midi_out.h"
#include "pattern.h"
#include "sequencer.h"
#include "storage.h"
#include "touch.h"
#include "ui.h"

#ifdef MIDI_NULL
static NullMidiOut s_out;
#else
static UsbMidiOut s_out;
#endif


static Project *s_project = nullptr;

void setup() {
#ifdef MIDI_NULL
  Serial.begin(115200);
#endif
  s_out.begin();  // start USB first so the host enumerates while the display boots

  // ~150 KB, in PSRAM: the sequencer only reads a few bytes per tick.
  s_project = static_cast<Project *>(ps_calloc(1, sizeof(Project)));
  if (!storage::load(*s_project)) loadDefaultProject(*s_project);

  display::begin();
  touch::begin();
  seq::begin(&s_out, s_project);
  ui::begin(s_project, &s_out);
}

void loop() {
  ui::update();  // MIDI input is polled by the sequencer task
  uint8_t mode, track;
  uint8_t percent;
  if (s_out.takeFreeze(percent)) ui::freeze(percent > 100 ? -1 : percent);
  InjectedTouch it;
  while (s_out.takeTouch(it)) touch::inject(it.x, it.y, it.down, it.t);
  if (s_out.takeUiCommand(mode, track)) {
    ui::show(mode, track);
  }
#ifndef MIDI_NULL
  if (s_out.takeDebugRequest()) {
    static char text[900];
    int n = snprintf(text, sizeof(text), "cin");
    for (int i = 0; i < 16; ++i) n += snprintf(text + n, sizeof(text) - n, " %lu", (unsigned long)s_out.cinCount[i]);
    n += snprintf(text + n, sizeof(text) - n, " | rt");
    for (int i = 0; i < 8; ++i) n += snprintf(text + n, sizeof(text) - n, " %lu", (unsigned long)s_out.realtimeCount[i]);
    n += snprintf(text + n, sizeof(text) - n, " | draw %lu ms (copy %lu bar %lu draw %lu push %lu us) cpu %lu | ",
                  (unsigned long)ui::drawMs(), (unsigned long)ui::drawPhase(0), (unsigned long)ui::drawPhase(1),
                  (unsigned long)ui::drawPhase(2), (unsigned long)display::pushUs(), (unsigned long)getCpuFrequencyMhz());
    n += touch::debug(text + n, sizeof(text) - n);
    if (n < int(sizeof(text)) - 80) seq::clockDebug(text + n, sizeof(text) - n);
    s_out.sendText(text);
  }
#endif
  if (s_out.takeScreenshotRequest()) {
    s_out.sendScreenshot(display::shown(), board::SCREEN_W, board::SCREEN_H);
  }
  storage::service(*s_project, seq::playing());
  delay(1);  // let lower-priority tasks on this core run
}
