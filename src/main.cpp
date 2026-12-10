// MIT License - Copyright (c) fintonlabs.com
//
// CYDSynth bring-up firmware: display, touch and USB MIDI on the JC3248W535.
// Eight note pads send C major (C4..C5) on MIDI channel 1 while held.

#include <Arduino.h>
#include <U8g2lib.h>

#include "board.h"
#include "display.h"
#include "midi_out.h"
#include "touch.h"

static const char *kVersion = "0.1.0";

// Palette (Obsidian Depth), see DESIGN.md
namespace col {
uint16_t bg, surface, border, text, muted, primary, accent, onPrimary;
}

#ifdef MIDI_NULL
static NullMidiOut s_out;
#else
static UsbMidiOut s_out;
#endif
static MidiOut &midi = s_out;

static const uint8_t kChannel = 1;
static const uint8_t kNotes[8] = {60, 62, 64, 65, 67, 69, 71, 72};
static const char *kNames[8] = {"C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5"};

struct Rect {
  int16_t x, y, w, h;
  bool hit(int16_t px, int16_t py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

static Rect s_pads[8];
static const Rect kInfoBtn{board::SCREEN_W - 44, 0, 44, 40};
static const Rect kDialog{90, 80, 300, 160};
static const Rect kDialogClose{90 + 300 - 96, 80 + 160 - 48, 84, 36};
static const Rect kDialogUpdate{90 + 12, 80 + 160 - 48, 120, 36};

static int s_heldPad = -1;
static bool s_infoOpen = false;
static bool s_touchOk = false;
static bool s_lastUsb = false;
static touch::Point s_lastTouch{false, -1, -1, -1, -1};
static bool s_dirty = true;

static void layoutPads() {
  const int16_t margin = 8, gap = 8, top = 200, h = 112;
  const int16_t w = (board::SCREEN_W - 2 * margin - 7 * gap) / 8;
  for (int i = 0; i < 8; ++i) {
    s_pads[i] = {int16_t(margin + i * (w + gap)), top, w, h};
  }
}

static void textAt(Arduino_GFX *g, int16_t x, int16_t baseline, const char *s, uint16_t c) {
  g->setTextColor(c);
  g->setCursor(x, baseline);
  g->print(s);
}

// Spleen 8x16 is monospaced: 8px per glyph.
static void textCentered(Arduino_GFX *g, const Rect &r, int16_t baseline, const char *s, uint16_t c) {
  const int16_t w = int16_t(strlen(s)) * 8;
  textAt(g, r.x + (r.w - w) / 2, baseline, s, c);
}

static void drawInfoDialog(Arduino_GFX *g) {
  g->fillRect(0, 0, board::SCREEN_W, board::SCREEN_H, col::bg);  // plain backdrop
  g->fillRoundRect(kDialog.x, kDialog.y, kDialog.w, kDialog.h, 8, col::surface);
  g->drawRoundRect(kDialog.x, kDialog.y, kDialog.w, kDialog.h, 8, col::border);

  g->setFont(u8g2_font_spleen8x16_mr);
  char line[40];
  snprintf(line, sizeof(line), "CYDSynth %s", kVersion);
  textAt(g, kDialog.x + 16, kDialog.y + 32, line, col::text);
  textAt(g, kDialog.x + 16, kDialog.y + 58, "Made by FintonLabs", col::text);
  textAt(g, kDialog.x + 16, kDialog.y + 80, "fintonlabs.com", col::muted);

  g->fillRoundRect(kDialogClose.x, kDialogClose.y, kDialogClose.w, kDialogClose.h, 6, col::border);
  textCentered(g, kDialogClose, kDialogClose.y + 24, "Close", col::text);

  g->drawRoundRect(kDialogUpdate.x, kDialogUpdate.y, kDialogUpdate.w, kDialogUpdate.h, 6, col::border);
  textCentered(g, kDialogUpdate, kDialogUpdate.y + 24, "Update mode", col::muted);
}

static void showUpdateModeAndReboot() {
  Arduino_Canvas *g = display::gfx();
  g->fillScreen(col::bg);
  g->setFont(u8g2_font_spleen8x16_mr);
  textAt(g, 24, 150, "Update mode: waiting for firmware", col::text);
  textAt(g, 24, 176, "Run: pio run -t upload", col::muted);
  display::flush();
  delay(50);
  enterBootloader();
}

static void draw() {
  Arduino_Canvas *g = display::gfx();
  if (s_infoOpen) {
    drawInfoDialog(g);
    display::flush();
    return;
  }

  g->fillScreen(col::bg);

  // Top bar
  g->drawFastHLine(0, 40, board::SCREEN_W, col::border);
  g->setFont(u8g2_font_spleen8x16_mr);
  textAt(g, 12, 26, "CYDSynth", col::text);
  char up[16];
  snprintf(up, sizeof(up), "%lus", (unsigned long)(millis() / 1000));
  textAt(g, 120, 26, up, col::muted);

  const bool usb = midi.connected();
  textAt(g, 300, 26, usb ? "USB MIDI ready" : "USB not mounted", usb ? col::primary : col::muted);

  // Info button: outlined "i"
  g->drawRoundRect(kInfoBtn.x + 8, 6, 28, 28, 6, col::border);
  textCentered(g, Rect{kInfoBtn.x + 8, 6, 28, 28}, 26, "i", col::text);

  // Diagnostics
  char line[64];
  textAt(g, 12, 72, "Touch", col::muted);
  if (!s_touchOk) {
    textAt(g, 92, 72, "controller not found on I2C", col::accent);
  } else if (s_lastTouch.rawX >= 0) {
    snprintf(line, sizeof(line), "x %3d  y %3d   raw %3d,%3d", s_lastTouch.x, s_lastTouch.y,
             s_lastTouch.rawX, s_lastTouch.rawY);
    textAt(g, 92, 72, line, col::text);
  } else {
    textAt(g, 92, 72, "tap anywhere", col::text);
  }
  const MidiOut::Stats st = midi.stats();
  snprintf(line, sizeof(line), "ch %d   sent %lu   dropped %lu", kChannel, (unsigned long)st.sent,
           (unsigned long)st.dropped);
  textAt(g, 12, 100, "MIDI", col::muted);
  textAt(g, 92, 100, line, col::text);

  // Last touch marker, so orientation can be checked against the finger.
  if (s_lastTouch.rawX >= 0) {
    g->drawFastHLine(s_lastTouch.x - 10, s_lastTouch.y, 21, col::accent);
    g->drawFastVLine(s_lastTouch.x, s_lastTouch.y - 10, 21, col::accent);
  }

  // Pads
  for (int i = 0; i < 8; ++i) {
    const Rect &r = s_pads[i];
    const bool held = (i == s_heldPad);
    g->fillRoundRect(r.x, r.y, r.w, r.h, 6, held ? col::primary : col::surface);
    if (!held) {
      g->drawRoundRect(r.x, r.y, r.w, r.h, 6, col::border);
    }
    textCentered(g, r, r.y + r.h - 14, kNames[i], held ? col::onPrimary : col::text);
  }

  display::flush();
}

static void releasePad() {
  if (s_heldPad >= 0) {
    midi.noteOff(kChannel, kNotes[s_heldPad]);
    s_heldPad = -1;
    s_dirty = true;
  }
}

static void handleTouch(const touch::Point &p, bool pressedEdge) {
  if (p.down) {
    s_lastTouch = p;
    s_dirty = true;
  }

  if (s_infoOpen) {
    if (pressedEdge && kDialogUpdate.hit(p.x, p.y)) {
      showUpdateModeAndReboot();
    }
    if (pressedEdge && (kDialogClose.hit(p.x, p.y) || !kDialog.hit(p.x, p.y))) {
      s_infoOpen = false;
      s_dirty = true;
    }
    return;
  }

  if (!p.down) {
    releasePad();
    return;
  }

  if (pressedEdge && kInfoBtn.hit(p.x, p.y)) {
    releasePad();
    s_infoOpen = true;
    s_dirty = true;
    return;
  }

  int pad = -1;
  for (int i = 0; i < 8; ++i) {
    if (s_pads[i].hit(p.x, p.y)) {
      pad = i;
      break;
    }
  }
  // Sliding across pads retriggers, like a keyboard glissando.
  if (pad != s_heldPad) {
    releasePad();
    if (pad >= 0) {
      midi.noteOn(kChannel, kNotes[pad], 100);
      s_heldPad = pad;
      s_dirty = true;
    }
  }
}

void setup() {
#ifdef MIDI_NULL
  Serial.begin(115200);
#endif
  midi.begin();  // start USB first so the host enumerates while the display boots

  display::begin();
  Arduino_Canvas *g = display::gfx();
  col::bg = g->color565(0x0f, 0x0f, 0x0f);
  col::surface = g->color565(0x1a, 0x1a, 0x1a);
  col::border = g->color565(0x33, 0x33, 0x33);
  col::text = g->color565(0xf5, 0xf5, 0xf5);
  col::muted = g->color565(0x9a, 0x9a, 0x9a);
  col::primary = g->color565(0x00, 0xd4, 0xaa);
  col::accent = g->color565(0xff, 0x6b, 0x9d);
  col::onPrimary = g->color565(0x0f, 0x0f, 0x0f);

  s_touchOk = touch::begin();

  layoutPads();
  draw();
}

void loop() {
  static uint32_t lastPoll = 0;
  static bool wasDown = false;

  const uint32_t now = millis();
  midi.poll();
  if (s_touchOk && now - lastPoll >= 10) {
    lastPoll = now;
    const touch::Point p = touch::read();
    handleTouch(p, p.down && !wasDown);
    wasDown = p.down;
  }

#ifdef SELFTEST
  // Sends C4 once a second so USB MIDI can be checked without touching the screen.
  static uint32_t lastTick = 0;
  if (now - lastTick >= 1000) {
    lastTick = now;
    midi.noteOn(kChannel, 60, 100);
    midi.noteOff(kChannel, 60);
    s_dirty = true;
  }
#endif

  const bool usb = midi.connected();
  if (usb != s_lastUsb) {
    s_lastUsb = usb;
    s_dirty = true;
  }

  static uint32_t lastBeat = 0;
  if (now - lastBeat >= 1000) {
    lastBeat = now;
    s_dirty = true;
#ifdef MIDI_NULL
    Serial.printf("alive %lus heap %u psram %u touch %d\n", (unsigned long)(now / 1000),
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram(), (int)s_touchOk);
#endif
  }

  if (s_dirty) {
    s_dirty = false;
    draw();
  }
  delay(1);  // let lower-priority tasks on this core run
}
