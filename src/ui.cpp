// MIT License - Copyright (c) fintonlabs.com
#include "ui.h"

#include <Arduino.h>
#include <U8g2lib.h>

#include "display.h"
#include "gfx.h"
#include "icons.h"
#include "sdcard.h"
#include "sequencer.h"
#include "storage.h"
#include "touch.h"

using gfx::RGB;

namespace ui {
namespace {

const char *kVersion = "0.5.0";

// ---- Colour ------------------------------------------------------------------
// Every track has its own hue (OP-Z style). The selected track tints the
// background, the active tab, the pads and the notes.
RGB s_trackColors[kTracks];
// Knob colours on the track page: blue, green, white, orange (OP-1).
const RGB kKnobColors[4] = {{0x3D, 0x8B, 0xFF}, {0x2E, 0xD4, 0x7A}, {0xF2, 0xF2, 0xF4}, {0xFF, 0x6A, 0x1A}};
const RGB kRed{0xFF, 0x3B, 0x30};
// Highlight: active tab, selection and playhead.
const RGB kHi{0x30, 0xD1, 0x58};
const RGB kGreen{0x2E, 0xD4, 0x7A};

RGB hsv(float h, float s, float v) {
  const float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.f, 2) - 1)), m = v - c;
  float r = 0, g = 0, b = 0;
  if (h < 60) r = c, g = x;
  else if (h < 120) r = x, g = c;
  else if (h < 180) g = c, b = x;
  else if (h < 240) g = x, b = c;
  else if (h < 300) r = x, b = c;
  else r = c, b = x;
  return {uint8_t((r + m) * 255), uint8_t((g + m) * 255), uint8_t((b + m) * 255)};
}

const uint8_t *kFontTiny = u8g2_font_spleen5x8_mr;
const uint8_t *kFontSmall = u8g2_font_spleen6x12_mr;
const uint8_t *kFontMid = u8g2_font_spleen8x16_mr;
const uint8_t *kFontLarge = u8g2_font_spleen12x24_mr;
const uint8_t *kFontBig = u8g2_font_spleen16x32_mn;
const uint8_t *kFontPad = u8g2_font_logisoso30_tn;  // bold numerals on the step pads

// ---- Layout (480 x 320): a 48px top bar, then one full-screen view ------------
struct Rect {
  int16_t x, y, w, h;
  bool hit(int px, int py, int slop = 0) const {
    return px >= x - slop && px < x + w + slop && py >= y - slop && py < y + h + slop;
  }
  int cx() const { return x + w / 2; }
  int cy() const { return y + h / 2; }
};

const Rect kPlay{6, 4, 40, 40};
const Rect kTempo{50, 4, 86, 40};
const Rect kChip{140, 4, 100, 40};
const Rect kInfo{444, 4, 32, 40};
constexpr int kBodyY = 52;
constexpr int kBodyH = 262;

enum View : uint8_t { V_PADS, V_NOTES, V_VEL, V_TRACK, V_FILES, V_TRACKS, V_INFO };
const Icon *kTabIcons[5] = {&kIcon_steps, &kIcon_notes, &kIcon_velocity, &kIcon_track, &kIcon_sd};
Rect tabRect(int i) { return {int16_t(244 + i * 40), 4, 37, 40}; }

// 4 x 4 grid filling the body: pads, tracks.
Rect cell4(int i) { return {int16_t(6 + (i % 4) * 119), int16_t(kBodyY + (i / 4) * 67), 111, 59}; }

// Notes: key column plus 16 x 12 grid.
const Rect kKeys{6, kBodyY, 44, 252};
constexpr int kGridX = 56, kGridY = kBodyY, kColW = 26, kRowH = 21, kRows = 12;

// Velocity: 16 sliders.
Rect velRect(int i) { return {int16_t(10 + i * 29), kBodyY, 25, kBodyH}; }

// Track page: four knobs, then five keys.
constexpr int kKnobCy = kBodyY + 62, kKnobR = 34;
int knobCx(int i) { return 64 + i * 117; }
Rect keyRect(int i) { return {int16_t(6 + i * 95), int16_t(kBodyY + 152), 87, 108}; }
enum Key : uint8_t { K_TYPE, K_SWING, K_SEND, K_MUTE, K_CLEAR };

// Files: 4 x 4 slots, side column.
Rect slotRect(int i) { return {int16_t(6 + (i % 4) * 87), int16_t(kBodyY + (i / 4) * 67), 79, 59}; }
Rect sideRect(int i) { return {354, int16_t(kBodyY + i * 67), 120, 59}; }

const Rect kDialog{80, 70, 320, 200};
const Rect kDialogClose{kDialog.x + kDialog.w - 104, kDialog.y + kDialog.h - 52, 92, 40};
const Rect kDialogUpdate{kDialog.x + 12, kDialog.y + kDialog.h - 52, 140, 40};

enum Field : uint8_t { F_CH, F_PGM, F_NOTE, F_LEN, F_SWING, F_BPM, F_NONE };
const char *kKnobNames[4] = {"channel", "program", "note", "length"};
const Icon *kKnobIcons[4] = {&kIcon_channel, &kIcon_program, &kIcon_note, &kIcon_length};

// ---- State -------------------------------------------------------------------
Pattern *P = nullptr;
MidiOut *M = nullptr;

int s_sel = 0;
View s_view = V_PADS;
View s_returnView = V_PADS;  // where the track grid goes back to
int s_noteTop = 67;          // highest note shown in the notes grid
int s_slot = 0;
bool s_dirty = true;
int s_bgTrack = -1;
uint32_t s_lastStepCounter = 0;
bool s_lastUsb = false;
uint32_t s_armedAt = 0;      // clear / overwrite confirmation
Key s_armedKey = K_CLEAR;
bool s_armedSave = false;
char s_status[32] = "";

enum Target : uint8_t { T_NONE, T_FIELD, T_PADS, T_GRID, T_KEYS, T_VEL, T_TRACKCELL, T_OTHER };
struct Press {
  bool active = false;
  Target target = T_NONE;
  Field field = F_NONE;
  int index = -1;
  int16_t x0 = 0, y0 = 0;
  uint32_t t0 = 0;
  int startValue = 0;
  bool dragged = false;
  bool paintOn = false;
  bool longDone = false;
  int last = -1;
} s_press;

Track &cur() { return P->tracks[s_sel]; }
RGB trackColor() { return s_trackColors[s_sel]; }

void changed() {
  s_dirty = true;
  storage::markChanged();
}

bool armed(uint32_t now) { return s_armedAt && now - s_armedAt < 2000; }

// ---- Value model -------------------------------------------------------------
int getValue(Field f) {
  Track &t = cur();
  switch (f) {
    case F_CH: return t.channel;
    case F_PGM: return t.program == kNoProgram ? -1 : t.program;
    case F_NOTE: return t.note;
    case F_LEN: return t.length;
    case F_SWING: return P->swing;
    case F_BPM: return P->bpm;
    default: return 0;
  }
}

void setValue(Field f, int v) {
  Track &t = cur();
  const int old = getValue(f);
  switch (f) {
    case F_CH: t.channel = constrain(v, 1, 16); break;
    case F_PGM: t.program = v < 0 ? kNoProgram : uint8_t(constrain(v, 0, 127)); break;
    case F_NOTE: {
      const uint8_t n = constrain(v, 0, 127);
      // On drum tracks the note is the sound, so every step follows it.
      if (t.type == TrackType::Drum) {
        for (Step &s : t.steps) s.note = n;
      }
      t.note = n;
      break;
    }
    case F_LEN: t.length = constrain(v, 1, kSteps); break;
    case F_SWING: P->swing = constrain(v, 50, 75); break;
    case F_BPM:
      P->bpm = constrain(v, 40, 240);
      seq::setBpm(P->bpm);
      break;
    default: return;
  }
  if (getValue(f) == old) return;
  changed();
  if (f == F_NOTE && !seq::playing()) seq::preview(t.channel, t.note, 100);
}

// Pixels of drag per unit; right or up increases.
int dragScale(Field f) {
  switch (f) {
    case F_BPM: return 4;
    case F_NOTE: case F_PGM: return 5;
    case F_SWING: return 6;
    default: return 12;
  }
}

void sendProgramNow() {
  const Track &t = cur();
  if (t.program == kNoProgram) return;
  seq::sendProgram(t.channel, t.program);
  snprintf(s_status, sizeof(s_status), "sent pgm %d on ch %d", t.program + 1, t.channel);
}

// ---- Drawing: top bar ----------------------------------------------------------
void drawTopBar() {
  const bool playing = seq::playing();
  if (playing) gfx::circle(kPlay.cx(), kPlay.cy(), 20, gfx::kWhite);
  else gfx::glass(kPlay.x, kPlay.y, kPlay.w, kPlay.h, 20);
  gfx::iconCentered(playing ? kIcon_stop : kIcon_play, kPlay.cx() + (playing ? 0 : 1), kPlay.cy(),
                    playing ? gfx::kInk : gfx::kWhite);

  const bool tempoActive = s_press.active && s_press.field == F_BPM;
  gfx::glass(kTempo.x, kTempo.y, kTempo.w, kTempo.h, 14, tempoActive ? 50 : 22);
  char buf[16];
  snprintf(buf, sizeof(buf), "%d", P->bpm);
  gfx::text(kTempo.x + 8, kTempo.y + 34, buf, gfx::kWhite, kFontBig);
  gfx::text(kTempo.x + 8 + int(strlen(buf)) * 16 + 3, kTempo.y + 34, "bpm", gfx::kGrey, kFontTiny);

  // Current track: tap for the 16-track grid.
  const Track &t = cur();
  const bool chipActive = s_view == V_TRACKS;
  if (chipActive) gfx::fill(kChip.x, kChip.y, kChip.w, kChip.h, 14, kHi, 235);
  else gfx::glass(kChip.x, kChip.y, kChip.w, kChip.h, 14);
  const RGB fg = chipActive ? gfx::kInk : gfx::kWhite;
  gfx::circle(kChip.x + 16, kChip.cy(), 7, chipActive ? gfx::kInk : trackColor());
  gfx::text(kChip.x + 30, kChip.y + 19, t.name, fg, kFontMid);
  snprintf(buf, sizeof(buf), "%d  ch %d", s_sel + 1, t.channel);
  gfx::text(kChip.x + 30, kChip.y + 33, buf, chipActive ? gfx::kInk : gfx::kGrey, kFontTiny);

  for (int i = 0; i < 5; ++i) {
    const Rect r = tabRect(i);
    const bool active = s_view == i;
    if (active) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    gfx::iconCentered(*kTabIcons[i], r.cx(), r.cy(), active ? gfx::kInk : gfx::kWhite);
  }

  gfx::glass(kInfo.x, kInfo.y, kInfo.w, kInfo.h, 14);
  gfx::iconCentered(kIcon_info, kInfo.cx(), kInfo.cy(), M->connected() ? gfx::kWhite : gfx::kGrey);
}

// ---- Drawing: views -------------------------------------------------------------
void drawPads() {
  const Track &t = cur();
  const RGB c = trackColor();
  const int8_t pos = seq::position(s_sel);
  char buf[8];
  for (int i = 0; i < kSteps; ++i) {
    const Rect r = cell4(i);
    if (i >= t.length) {
      gfx::fill(r.x, r.y, r.w, r.h, 14, gfx::kWhite, 8);
      continue;
    }
    const Step &s = t.steps[i];
    const bool head = i == pos;
    if (s.on) gfx::fill(r.x, r.y, r.w, r.h, 14, c, uint8_t(140 + s.vel * 105 / 127));
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    if (head) {
      // Playhead: green frame, two pixels thick.
      gfx::fill(r.x - 3, r.y - 3, r.w + 6, 3, 1, kHi);
      gfx::fill(r.x - 3, r.y + r.h, r.w + 6, 3, 1, kHi);
      gfx::fill(r.x - 3, r.y, 3, r.h, 1, kHi);
      gfx::fill(r.x + r.w, r.y, 3, r.h, 1, kHi);
    }
    // Big, bold, white step number, centred; a shadow keeps it legible on lit pads.
    snprintf(buf, sizeof(buf), "%d", i + 1);
    gfx::textBoxCentered(r.cx(), r.cy(), buf, head && !s.on ? kHi : gfx::kWhite, kFontPad, s.on);
    if (s.on) {
      if (t.type == TrackType::Lead) {
        noteName(s.note, buf, sizeof(buf));
        gfx::text(r.x + 8, r.y + 14, buf, gfx::kInk, kFontSmall);
      }
      gfx::fill(r.x + 10, r.y + r.h - 9, (r.w - 20) * s.vel / 127, 3, 1, gfx::kInk, 150);  // velocity
    }
  }
}

bool isBlackKey(int n) {
  const int k = n % 12;
  return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

void drawNotes() {
  const Track &t = cur();
  const RGB c = trackColor();
  const int8_t pos = seq::position(s_sel);
  char buf[8];

  // Key column: a mini keyboard; drag it to scroll, tap to hear a note.
  gfx::glass(kKeys.x, kKeys.y, kKeys.w, kKeys.h, 12);
  for (int r = 0; r < kRows; ++r) {
    const int n = s_noteTop - r;
    const int y = kGridY + r * kRowH;
    if (isBlackKey(n)) gfx::fill(kKeys.x + 2, y + 1, kKeys.w - 4, kRowH - 2, 4, gfx::kInk, 150);
    noteName(uint8_t(n), buf, sizeof(buf));
    gfx::text(kKeys.x + 7, y + 15, buf, n % 12 == 0 ? gfx::kWhite : gfx::kGrey, kFontSmall);
  }

  // Grid
  const int gw = kSteps * kColW, gh = kRows * kRowH;
  gfx::glass(kGridX - 2, kGridY, gw + 4, gh, 12, 14, 40, 90);
  for (int r = 0; r < kRows; ++r) {
    const int n = s_noteTop - r;
    const int y = kGridY + r * kRowH;
    if (isBlackKey(n)) gfx::fill(kGridX, y, gw, kRowH, 0, gfx::kInk, 70);
    if (r > 0) gfx::fill(kGridX, y, gw, 1, 0, gfx::kWhite, n % 12 == 11 ? 50 : 16);
  }
  for (int i = 1; i < kSteps; ++i) {
    gfx::fill(kGridX + i * kColW, kGridY, 1, gh, 0, gfx::kWhite, i % 4 == 0 ? 60 : 18);
  }
  for (int i = 0; i < kSteps; ++i) {
    const int x = kGridX + i * kColW;
    if (i >= t.length) {
      gfx::fill(x, kGridY, kColW, gh, 0, gfx::kInk, 150);
      continue;
    }
    if (i == pos) gfx::fill(x, kGridY, kColW, gh, 0, kHi, 60);
    const Step &s = t.steps[i];
    if (!s.on) continue;
    const int row = s_noteTop - s.note;
    if (row < 0) {
      gfx::fill(x + 4, kGridY + 2, kColW - 8, 4, 2, c, 255);  // note above the view
    } else if (row >= kRows) {
      gfx::fill(x + 4, kGridY + gh - 6, kColW - 8, 4, 2, c, 255);  // below
    } else {
      gfx::fill(x + 2, kGridY + row * kRowH + 2, kColW - 4, kRowH - 4, 5, c, uint8_t(150 + s.vel * 105 / 127));
    }
  }
}

void drawVelocity() {
  const Track &t = cur();
  const RGB c = trackColor();
  const int8_t pos = seq::position(s_sel);
  char buf[8];
  for (int i = 0; i < kSteps; ++i) {
    const Rect r = velRect(i);
    if (i >= t.length) {
      gfx::fill(r.x, r.y, r.w, r.h, 9, gfx::kWhite, 8);
      continue;
    }
    const Step &s = t.steps[i];
    gfx::glass(r.x, r.y, r.w, r.h, 9);
    const int top = r.y + 22, bottom = r.y + r.h - 20;
    const int fh = (bottom - top) * (s.vel - 1) / 126;
    gfx::fill(r.x + 4, bottom - fh, r.w - 8, fh + 4, 5, s.on ? c : gfx::kWhite, s.on ? 235 : 40);
    snprintf(buf, sizeof(buf), "%d", s.vel);
    gfx::textCentered(r.cx(), r.y + 15, buf, s.on ? gfx::kWhite : gfx::kGrey, kFontTiny, 5);
    snprintf(buf, sizeof(buf), "%d", i + 1);
    gfx::textCentered(r.cx(), r.y + r.h - 6, buf, i % 4 == 0 ? gfx::kWhite : gfx::kGrey, kFontTiny, 5);
    if (i == pos) gfx::fill(r.x, r.y + r.h - 3, r.w, 3, 1, kHi);
  }
}

void drawKnob(int i, Field f, int value, int lo, int hi, const char *valueText) {
  const int cx = knobCx(i);
  const bool active = s_press.active && s_press.field == f;
  gfx::circle(cx, kKnobCy, kKnobR - 7, active ? kHi : gfx::kWhite, active ? 90 : 24);
  gfx::arc(cx, kKnobCy, kKnobR, 5, -135, 135, gfx::kWhite, 40);
  const float frac = hi > lo ? float(value - lo) / (hi - lo) : 0.f;
  if (value >= lo) gfx::arc(cx, kKnobCy, kKnobR, 5, -135, -135 + 270.f * frac, kKnobColors[i], 255);
  gfx::textCentered(cx, kKnobCy + 6, valueText, gfx::kWhite, kFontMid, 8);
  gfx::icon(*kKnobIcons[i], cx - 30, kKnobCy + 44, gfx::kGrey);
  gfx::text(cx - 8, kKnobCy + 57, kKnobNames[i], gfx::kGrey, kFontSmall);
}

void drawKey(int i, const Icon &ic, const char *label, bool lit, RGB litColor, bool enabled = true) {
  const Rect r = keyRect(i);
  if (lit) gfx::fill(r.x, r.y, r.w, r.h, 16, litColor, 235);
  else gfx::glass(r.x, r.y, r.w, r.h, 16);
  const RGB fg = lit ? gfx::kInk : gfx::kWhite;
  gfx::iconCentered(ic, r.cx(), r.y + 38, fg, enabled ? 255 : 70);
  gfx::textCentered(r.cx(), r.y + r.h - 22, label, enabled ? fg : gfx::kGrey, kFontSmall, 6);
}

void drawTrackPage() {
  const Track &t = cur();
  const uint32_t now = millis();
  char buf[16];
  snprintf(buf, sizeof(buf), "%d", t.channel);
  drawKnob(0, F_CH, t.channel, 1, 16, buf);
  if (t.program == kNoProgram) snprintf(buf, sizeof(buf), "off");
  else snprintf(buf, sizeof(buf), "%d", t.program + 1);
  drawKnob(1, F_PGM, t.program == kNoProgram ? -1 : t.program, 0, 127, buf);
  noteName(t.note, buf, sizeof(buf));
  drawKnob(2, F_NOTE, t.note, 0, 127, buf);
  snprintf(buf, sizeof(buf), "%d", t.length);
  drawKnob(3, F_LEN, t.length, 1, 16, buf);

  drawKey(K_TYPE, t.type == TrackType::Drum ? kIcon_drum : kIcon_lead, t.type == TrackType::Drum ? "drum" : "lead",
          false, gfx::kWhite);
  // Swing (global): value with a small gauge; drag or tap the ends.
  {
    const Rect r = keyRect(K_SWING);
    const bool active = s_press.active && s_press.field == F_SWING;
    gfx::glass(r.x, r.y, r.w, r.h, 16, active ? 50 : 22);
    gfx::arc(r.cx(), r.y + 38, 18, 4, -135, 135, gfx::kWhite, 40);
    gfx::arc(r.cx(), r.y + 38, 18, 4, -135, -135 + 270.f * (P->swing - 50) / 25.f, gfx::kWhite, 255);
    snprintf(buf, sizeof(buf), "%d%%", P->swing);
    gfx::textCentered(r.cx(), r.y + r.h - 22, buf, gfx::kWhite, kFontSmall, 6);
    gfx::textCentered(r.cx(), r.y + r.h - 9, "swing", gfx::kGrey, kFontTiny, 5);
  }
  if (t.program == kNoProgram) snprintf(buf, sizeof(buf), "send pgm");
  else snprintf(buf, sizeof(buf), "pgm %d", t.program + 1);
  drawKey(K_SEND, kIcon_send, buf, false, gfx::kWhite, t.program != kNoProgram);
  drawKey(K_MUTE, t.muted ? kIcon_mute : kIcon_unmute, t.muted ? "muted" : "mute", t.muted, kRed);
  const bool clearArmed = armed(now) && s_armedKey == K_CLEAR && !s_armedSave;
  drawKey(K_CLEAR, kIcon_clear, clearArmed ? "sure?" : "clear", clearArmed, kRed);
}

void drawTracks() {
  char buf[24];
  for (int i = 0; i < kTracks; ++i) {
    const Rect r = cell4(i);
    const Track &t = P->tracks[i];
    const RGB c = s_trackColors[i];
    const bool sel = i == s_sel;
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    const RGB fg = sel ? gfx::kInk : (t.muted ? gfx::kGrey : gfx::kWhite);
    const int8_t pos = seq::position(i);
    const bool hit = pos >= 0 && t.steps[pos].on && !t.muted;
    if (t.muted) gfx::ring(r.x + 18, r.y + 18, 7, 2, sel ? gfx::kInk : c);
    else gfx::circle(r.x + 18, r.y + 18, 7, sel ? gfx::kInk : c);
    if (hit) gfx::ring(r.x + 18, r.y + 18, 11, 2, sel ? gfx::kInk : gfx::kWhite);
    gfx::text(r.x + 34, r.y + 23, t.name, fg, kFontMid);
    if (t.program == kNoProgram) snprintf(buf, sizeof(buf), "ch %d", t.channel);
    else snprintf(buf, sizeof(buf), "ch %d  pgm %d", t.channel, t.program + 1);
    gfx::text(r.x + 12, r.y + 48, buf, sel ? gfx::kInk : gfx::kGrey, kFontSmall);
    if (t.muted) gfx::text(r.x + r.w - 40, r.y + 48, "muted", sel ? gfx::kInk : kRed, kFontSmall);
  }
}

void drawFiles() {
  const uint32_t now = millis();
  const bool sd = sdcard::mounted();
  char buf[24];
  for (int i = 0; i < sdcard::kSlots; ++i) {
    const Rect r = slotRect(i);
    const bool used = sd && sdcard::slotUsed(i);
    const bool sel = i == s_slot;
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14, used ? 34 : 14);
    const RGB fg = sel ? gfx::kInk : (used ? gfx::kWhite : gfx::kGrey);
    snprintf(buf, sizeof(buf), "%02d", i + 1);
    gfx::text(r.x + 10, r.y + 26, buf, fg, kFontLarge);
    if (used) gfx::icon(kIcon_save, r.x + r.w - 30, r.y + r.h - 30, fg, sel ? 255 : 160);
  }

  // Side column: card state, save, load, status.
  Rect r = sideRect(0);
  gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_sd, r.x + 10, r.cy() - 11, sd ? kGreen : gfx::kGrey);
  gfx::text(r.x + 40, r.cy() + 5, sd ? "card ok" : "no card", sd ? gfx::kWhite : gfx::kGrey, kFontSmall);

  const bool saveArmed = armed(now) && s_armedSave;
  r = sideRect(1);
  if (saveArmed) gfx::fill(r.x, r.y, r.w, r.h, 14, kRed, 235);
  else gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_save, r.x + 10, r.cy() - 11, saveArmed ? gfx::kInk : gfx::kWhite, sd ? 255 : 70);
  gfx::text(r.x + 40, r.cy() + 5, saveArmed ? "replace?" : "save", saveArmed ? gfx::kInk : (sd ? gfx::kWhite : gfx::kGrey),
            kFontMid);

  const bool canLoad = sd && sdcard::slotUsed(s_slot);
  r = sideRect(2);
  gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_load, r.x + 10, r.cy() - 11, gfx::kWhite, canLoad ? 255 : 70);
  gfx::text(r.x + 40, r.cy() + 5, "load", canLoad ? gfx::kWhite : gfx::kGrey, kFontMid);

  r = sideRect(3);
  gfx::text(r.x + 4, r.y + 20, s_status, gfx::kGrey, kFontSmall);
}

void drawInfo() {
  gfx::glass(kDialog.x, kDialog.y, kDialog.w, kDialog.h, 20, 34, 60, 140);
  gfx::iconCentered(kIcon_info, kDialog.x + 28, kDialog.y + 30, gfx::kWhite);
  char line[48];
  snprintf(line, sizeof(line), "CYDSynth %s", kVersion);
  gfx::text(kDialog.x + 48, kDialog.y + 35, line, gfx::kWhite, kFontMid);
  gfx::text(kDialog.x + 20, kDialog.y + 64, "Made by FintonLabs", gfx::kWhite, kFontMid);
  gfx::text(kDialog.x + 20, kDialog.y + 82, "fintonlabs.com", gfx::kGrey, kFontSmall);
  gfx::text(kDialog.x + 20, kDialog.y + 100, "Icons: Solar by 480 Design, CC BY 4.0", gfx::kGrey, kFontSmall);
  const MidiOut::Stats st = M->stats();
  snprintf(line, sizeof(line), "USB %s  sent %lu  dropped %lu", M->connected() ? "on" : "off",
           (unsigned long)st.sent, (unsigned long)st.dropped);
  gfx::text(kDialog.x + 20, kDialog.y + 118, line, gfx::kGrey, kFontSmall);

  gfx::fill(kDialogClose.x, kDialogClose.y, kDialogClose.w, kDialogClose.h, 14, gfx::kWhite, 235);
  gfx::textCentered(kDialogClose.cx(), kDialogClose.cy() + 5, "close", gfx::kInk, kFontMid, 8);
  gfx::glass(kDialogUpdate.x, kDialogUpdate.y, kDialogUpdate.w, kDialogUpdate.h, 14);
  gfx::icon(kIcon_upload, kDialogUpdate.x + 12, kDialogUpdate.cy() - 9, gfx::kGrey);
  gfx::text(kDialogUpdate.x + 38, kDialogUpdate.cy() + 5, "update", gfx::kWhite, kFontMid);
}

void draw() {
  if (s_bgTrack != s_sel) {
    gfx::renderBackground(trackColor());
    s_bgTrack = s_sel;
  }
  gfx::beginFrame();
  if (s_view == V_INFO) {
    drawInfo();
  } else {
    drawTopBar();
    switch (s_view) {
      case V_PADS: drawPads(); break;
      case V_NOTES: drawNotes(); break;
      case V_VEL: drawVelocity(); break;
      case V_TRACK: drawTrackPage(); break;
      case V_FILES: drawFiles(); break;
      case V_TRACKS: drawTracks(); break;
      default: break;
    }
  }
  display::flush();
}

// ---- Touch ---------------------------------------------------------------------
void selectTrack(int i) {
  s_sel = constrain(i, 0, kTracks - 1);
  s_noteTop = constrain(int(cur().note) + 7, kRows - 1, 127);
  s_dirty = true;
}

void openView(View v) {
  if (v == V_FILES) {
    sdcard::refresh();
    s_status[0] = 0;
  }
  s_view = v;
  s_armedAt = 0;
  s_dirty = true;
}

void padTouched(int i, bool first) {
  Track &t = cur();
  if (i < 0 || i >= t.length || i == s_press.last) return;
  Step &s = t.steps[i];
  if (first) s_press.paintOn = !s.on;  // the first pad decides: paint on or off
  if (s.on != s_press.paintOn) {
    s.on = s_press.paintOn;
    if (s.vel == 0) s.vel = 100;
    if (s.gate == 0) s.gate = defaultGate(t.type);
    if (s.on && first && !seq::playing()) seq::preview(t.channel, s.note, s.vel);
    changed();
  }
  s_press.last = i;
}

void gridTouched(int x, int y, bool first) {
  Track &t = cur();
  const int i = (x - kGridX) / kColW;
  const int row = (y - kGridY) / kRowH;
  if (x < kGridX || i < 0 || i >= kSteps || i >= t.length || row < 0 || row >= kRows) return;
  const uint8_t n = uint8_t(s_noteTop - row);
  const int key = i * 128 + n;
  if (key == s_press.last) return;
  Step &s = t.steps[i];
  if (first) s_press.paintOn = !(s.on && s.note == n);  // tapping a lit note removes it
  if (s_press.paintOn) {
    if (!s.on || s.note != n) {
      s.on = 1;
      s.note = n;
      if (s.vel == 0) s.vel = 100;
      if (s.gate == 0) s.gate = defaultGate(t.type);
      if (!seq::playing()) seq::preview(t.channel, n, s.vel);
      changed();
    }
  } else if (s.on && s.note == n) {
    s.on = 0;
    changed();
  }
  s_press.last = key;
}

void velTouched(int x, int y) {
  Track &t = cur();
  int i = -1;
  for (int k = 0; k < kSteps; ++k) {
    const Rect r = velRect(k);
    if (x >= r.x - 2 && x < r.x + r.w + 2) i = k;
  }
  if (i < 0 || i >= t.length) return;
  const Rect r = velRect(i);
  const int top = r.y + 22, bottom = r.y + r.h - 20;
  const float frac = constrain(float(bottom - y) / (bottom - top), 0.f, 1.f);
  const uint8_t v = uint8_t(1 + lroundf(frac * 126));
  if (t.steps[i].vel != v) {
    t.steps[i].vel = v;
    changed();
  }
}

Field knobAt(int x, int y) {
  for (int i = 0; i < 4; ++i) {
    const int dx = x - knobCx(i), dy = y - kKnobCy;
    if (dx * dx + dy * dy <= (kKnobR + 18) * (kKnobR + 18)) return Field(F_CH + i);
  }
  return F_NONE;
}

void startField(Field f) {
  s_press.target = T_FIELD;
  s_press.field = f;
  s_press.startValue = getValue(f);
  s_dirty = true;
}

void beginPress(const touch::Point &p) {
  s_press = Press{};
  s_press.active = true;
  s_press.x0 = p.x;
  s_press.y0 = p.y;
  s_press.t0 = millis();
  s_press.target = T_OTHER;
  const uint32_t now = millis();

  if (s_view == V_INFO) {
    if (kDialogUpdate.hit(p.x, p.y)) {
      gfx::beginFrame();
      gfx::glass(60, 120, 360, 80, 20);
      gfx::text(84, 158, "Update mode", gfx::kWhite, kFontMid);
      gfx::text(84, 180, "run: pio run -t upload", gfx::kGrey, kFontSmall);
      display::flush();
      seq::stop();
      delay(50);
      enterBootloader();
    } else if (kDialogClose.hit(p.x, p.y) || !kDialog.hit(p.x, p.y)) {
      openView(s_returnView);
    }
    return;
  }

  // Top bar
  if (p.y < kBodyY - 4) {
    if (kPlay.hit(p.x, p.y, 4)) {
      if (seq::playing()) seq::stop();
      else seq::play();
      s_dirty = true;
    } else if (kTempo.hit(p.x, p.y, 2)) {
      startField(F_BPM);
    } else if (kChip.hit(p.x, p.y, 2)) {
      if (s_view == V_TRACKS) openView(s_returnView);
      else {
        s_returnView = s_view;
        openView(V_TRACKS);
      }
    } else if (kInfo.hit(p.x, p.y, 4)) {
      if (s_view != V_TRACKS) s_returnView = s_view;
      openView(V_INFO);
    } else {
      for (int i = 0; i < 5; ++i) {
        if (tabRect(i).hit(p.x, p.y, 1)) openView(View(i));
      }
    }
    return;
  }

  switch (s_view) {
    case V_PADS:
      s_press.target = T_PADS;
      for (int i = 0; i < kSteps; ++i) {
        if (cell4(i).hit(p.x, p.y, 4)) padTouched(i, true);
      }
      break;
    case V_NOTES:
      if (p.x < kGridX - 2) {
        s_press.target = T_KEYS;
        s_press.startValue = s_noteTop;
      } else {
        s_press.target = T_GRID;
        gridTouched(p.x, p.y, true);
      }
      break;
    case V_VEL:
      s_press.target = T_VEL;
      velTouched(p.x, p.y);
      break;
    case V_TRACK: {
      const Field f = knobAt(p.x, p.y);
      if (f != F_NONE) {
        startField(f);
        break;
      }
      for (int k = 0; k < 5; ++k) {
        if (!keyRect(k).hit(p.x, p.y, 3)) continue;
        s_press.index = k;
        Track &t = cur();
        switch (Key(k)) {
          case K_TYPE:
            t.type = t.type == TrackType::Drum ? TrackType::Lead : TrackType::Drum;
            changed();
            break;
          case K_SWING: startField(F_SWING); break;
          case K_SEND: sendProgramNow(); s_dirty = true; break;
          case K_MUTE: t.muted ^= 1; changed(); break;
          case K_CLEAR:
            if (armed(now) && s_armedKey == K_CLEAR && !s_armedSave) {
              for (Step &s : t.steps) s.on = 0;
              s_armedAt = 0;
              changed();
            } else {
              s_armedAt = now;
              s_armedKey = K_CLEAR;
              s_armedSave = false;
              s_dirty = true;
            }
            break;
        }
      }
      break;
    }
    case V_TRACKS:
      for (int i = 0; i < kTracks; ++i) {
        if (cell4(i).hit(p.x, p.y, 4)) {
          s_press.target = T_TRACKCELL;
          s_press.index = i;
        }
      }
      break;
    case V_FILES:
      for (int i = 0; i < sdcard::kSlots; ++i) {
        if (slotRect(i).hit(p.x, p.y, 3)) {
          s_slot = i;
          s_armedAt = 0;
          s_dirty = true;
        }
      }
      if (sideRect(0).hit(p.x, p.y)) {
        sdcard::refresh();
        snprintf(s_status, sizeof(s_status), "%s", sdcard::mounted() ? "card ready" : "insert a card");
        s_dirty = true;
      }
      if (sideRect(1).hit(p.x, p.y) && sdcard::mounted()) {
        if (sdcard::slotUsed(s_slot) && !(armed(now) && s_armedSave)) {
          s_armedAt = now;  // replacing a saved pattern needs a second tap
          s_armedSave = true;
        } else {
          const bool ok = sdcard::save(s_slot, *P);
          snprintf(s_status, sizeof(s_status), ok ? "saved to %02d" : "save failed", s_slot + 1);
          s_armedAt = 0;
        }
        s_dirty = true;
      }
      if (sideRect(2).hit(p.x, p.y) && sdcard::mounted() && sdcard::slotUsed(s_slot)) {
        const bool ok = sdcard::load(s_slot, *P);
        if (ok) {
          seq::setBpm(P->bpm);
          s_bgTrack = -1;
          selectTrack(s_sel);
          storage::markChanged();
        }
        snprintf(s_status, sizeof(s_status), ok ? "loaded %02d" : "load failed", s_slot + 1);
        s_dirty = true;
      }
      break;
    default: break;
  }
}

void movePress(const touch::Point &p) {
  switch (s_press.target) {
    case T_PADS:
      for (int i = 0; i < kSteps; ++i) {
        if (cell4(i).hit(p.x, p.y)) padTouched(i, false);
      }
      break;
    case T_GRID: gridTouched(p.x, p.y, false); break;
    case T_VEL: velTouched(p.x, p.y); break;
    case T_KEYS: {
      // Drag the keyboard: down shows higher notes, like pulling a scroll.
      const int top = constrain(s_press.startValue + (p.y - s_press.y0) / kRowH, kRows - 1, 127);
      if (top != s_noteTop) {
        s_noteTop = top;
        s_press.dragged = true;
        s_dirty = true;
      }
      break;
    }
    case T_FIELD: {
      const int delta = (p.x - s_press.x0) - (p.y - s_press.y0);
      if (!s_press.dragged && abs(delta) > 10) s_press.dragged = true;
      if (s_press.dragged) setValue(s_press.field, s_press.startValue + delta / dragScale(s_press.field));
      break;
    }
    case T_TRACKCELL:
      if (!s_press.longDone && millis() - s_press.t0 > 600) {
        P->tracks[s_press.index].muted ^= 1;  // hold a track to mute it
        s_press.longDone = true;
        changed();
      }
      break;
    default: break;
  }
}

void endPress() {
  switch (s_press.target) {
    case T_FIELD:
      if (!s_press.dragged) {
        const Field f = s_press.field;
        int center;
        if (f == F_BPM) center = kTempo.cx();
        else if (f == F_SWING) center = keyRect(K_SWING).cx();
        else center = knobCx(f - F_CH);
        setValue(f, getValue(f) + (s_press.x0 < center ? -1 : 1));
      }
      if (s_press.field == F_PGM && cur().program != kNoProgram && !seq::playing()) sendProgramNow();
      break;
    case T_KEYS:
      if (!s_press.dragged) {
        const int row = (s_press.y0 - kGridY) / kRowH;
        if (row >= 0 && row < kRows) seq::preview(cur().channel, uint8_t(s_noteTop - row), 100);
      }
      break;
    case T_TRACKCELL:
      if (!s_press.longDone) {
        selectTrack(s_press.index);
        openView(s_returnView);  // pick a track and go straight back to editing
      }
      break;
    default: break;
  }
  s_press.active = false;
  s_dirty = true;
}

}  // namespace

void begin(Pattern *pattern, MidiOut *out) {
  P = pattern;
  M = out;
  for (int i = 0; i < kTracks; ++i) s_trackColors[i] = hsv(fmodf(18.f + i * 22.5f, 360.f), 0.78f, 1.f);
  gfx::begin();
  selectTrack(0);
  draw();
}

void show(uint8_t mode, uint8_t track) {
  selectTrack(track);
  if (mode <= V_INFO) openView(View(mode));
  draw();
}

void update() {
  static uint32_t lastPoll = 0;
  static bool wasDown = false;
  const uint32_t now = millis();

  if (now - lastPoll >= 10) {
    lastPoll = now;
    const touch::Point p = touch::read();
    if (p.down && !wasDown) beginPress(p);
    else if (p.down && s_press.active) movePress(p);
    else if (!p.down && wasDown && s_press.active) endPress();
    wasDown = p.down;
  }

  if (s_armedAt && now - s_armedAt >= 2000) {
    s_armedAt = 0;
    s_dirty = true;
  }
  const uint32_t sc = seq::stepCounter();
  if (sc != s_lastStepCounter) {
    s_lastStepCounter = sc;
    if (s_view != V_INFO && s_view != V_FILES) s_dirty = true;
  }
  const bool usb = M->connected();
  if (usb != s_lastUsb) {
    s_lastUsb = usb;
    s_dirty = true;
  }
  if (s_dirty) {
    s_dirty = false;
    draw();
  }
}

}  // namespace ui
