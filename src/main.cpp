// MIT License - Copyright (c) fintonlabs.com
//
// Glasshopper: touch MIDI step sequencer for the JC3248W535.
// Core 0 runs the sequencer task (all MIDI output); core 1 runs this loop
// (touch, drawing, MIDI input for the bootloader SysEx, pattern saving).

#include <Arduino.h>

#include "board.h"
#include "display.h"
#include "midi_ble.h"
#include "midi_out.h"
#include "pattern.h"
#include "sdcard.h"
#include "sequencer.h"
#include "storage.h"
#include "touch.h"
#include "ui.h"

#ifdef MIDI_NULL
static NullMidiOut s_out;
#else
// Everything the sequencer plays goes to USB and to the Bluetooth instrument.
class UsbAndBleOut : public UsbMidiOut {
 public:
  void send(const uint8_t *msg, uint8_t len) override {
    UsbMidiOut::send(msg, len);
    ble::send(msg, len);
  }
  void poll() override {
    UsbMidiOut::poll();
    uint8_t m[3];
    while (ble::receive(m)) {
      const uint8_t kind = m[0] & 0xF0;
      if (m[0] >= 0xF8) {
        if (realtimeHandler_) realtimeHandler_(m[0]);
      } else if ((kind == 0x80 || kind == 0x90) && noteHandler_) {
        noteHandler_((m[0] & 0x0F) + 1, m[1], kind == 0x90 ? m[2] : 0);
      }
    }
  }
};
static UsbAndBleOut s_out;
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
  ble::begin();
}

static uint32_t s_uiMax = 0, s_saveMax = 0;  // longest stalls of the main loop since the last report, ms

void loop() {
  // Before the UI: a lift waiting here through a slow save would look like a hold.
  InjectedTouch it;
  while (s_out.takeTouch(it)) touch::inject(it.x, it.y, it.down, it.t);
  const uint32_t t0 = millis();
  ui::update();  // MIDI input is polled by the sequencer task
  const uint32_t t1 = millis();
  uint8_t mode, track;
  uint8_t percent;
  if (s_out.takeFreeze(percent)) ui::freeze(percent > 100 ? -1 : percent);
  if (s_out.takeUiCommand(mode, track)) {
    ui::show(mode, track);
  }
#ifndef MIDI_NULL
  if (s_out.takeDebugRequest()) {
    static char text[900];
    // Why it last started: 1 power, 3 restart, 4 crash, 5-7 watchdogs, 9 brown-out.
    int n = snprintf(text, sizeof(text), "reset %d up %lu s | cin", int(esp_reset_reason()), (unsigned long)(millis() / 1000));
    for (int i = 0; i < 16; ++i) n += snprintf(text + n, sizeof(text) - n, " %lu", (unsigned long)s_out.cinCount[i]);
    n += snprintf(text + n, sizeof(text) - n, " | rt");
    for (int i = 0; i < 8; ++i) n += snprintf(text + n, sizeof(text) - n, " %lu", (unsigned long)s_out.realtimeCount[i]);
    n += snprintf(text + n, sizeof(text) - n, " | draw %lu ms (copy %lu bar %lu draw %lu push %lu us) cpu %lu | ",
                  (unsigned long)ui::drawMs(), (unsigned long)ui::drawPhase(0), (unsigned long)ui::drawPhase(1),
                  (unsigned long)ui::drawPhase(2), (unsigned long)display::pushUs(), (unsigned long)getCpuFrequencyMhz());
    n += snprintf(text + n, sizeof(text) - n, "req %lu served %lu | stall ui %lu save %lu ms | ble %d sent %lu dropped %lu heap %lu | ", (unsigned long)s_out.debugAt, (unsigned long)millis(), (unsigned long)s_uiMax, (unsigned long)s_saveMax, int(ble::state()),
                  (unsigned long)ble::sent(), (unsigned long)ble::dropped(), (unsigned long)ESP.getFreeHeap());
    s_uiMax = s_saveMax = 0;
    n += sdcard::debug(text + n, sizeof(text) - n);
    n += snprintf(text + n, sizeof(text) - n, " | ");
    n += touch::debug(text + n, sizeof(text) - n);
    if (n < int(sizeof(text)) - 80) seq::clockDebug(text + n, sizeof(text) - n);
    s_out.sendText(text);
  }
#endif
  if (s_out.takeScreenshotRequest()) {
    s_out.sendScreenshot(display::shown(), board::SCREEN_W, board::SCREEN_H);
  }
  const uint32_t t3 = millis();
  storage::service(*s_project, seq::playing());
  const uint32_t t2 = millis();
  s_uiMax = max(s_uiMax, t1 - t0);
  s_saveMax = max(s_saveMax, t2 - t3);
  ble::service(seq::playing());
  delay(1);  // let lower-priority tasks on this core run
}
