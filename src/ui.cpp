// MIT License - Copyright (c) fintonlabs.com
#include "ui.h"

#include <Arduino.h>
#include <U8g2lib.h>

#include "board.h"
#include "display.h"
#include "gfx.h"
#include "groove.h"
#include "icons.h"
#include "midi_ble.h"
#include "sdcard.h"
#include "sequencer.h"
#include "storage.h"
#include "touch.h"

using gfx::RGB;

namespace ui {
namespace {

const char *kVersion = "0.14.0";

// ---- Colour ------------------------------------------------------------------
// Every track has its own hue (OP-Z style); it tints the backdrop, lit pads
// and notes. Green marks what is active: tab, selection, playhead.
RGB s_trackColors[kTracks];
// Knob colours on the track page (OP-1 blue, green, white, orange, plus yellow).
const RGB kBlue{0x3D, 0x8B, 0xFF}, kGreen{0x2E, 0xD4, 0x7A}, kOrange{0xFF, 0x6A, 0x1A}, kYellow{0xFF, 0xC2, 0x1A},
    kPink{0xFF, 0x5F, 0xA2};
const RGB kRed{0xFF, 0x3B, 0x30};
RGB kHi{0x30, 0xD1, 0x58};  // green in glass, white in flat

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
const uint8_t *kFontValue = u8g2_font_logisoso42_tn;   // value panel: plain numbers
const uint8_t *kFontValueText = u8g2_font_spleen16x32_mr;  // value panel: note names, units
const uint8_t *kFontPad = u8g2_font_logisoso26_tn;  // bold numerals on pads and page keys

// ---- Layout (480 x 320) -------------------------------------------------------
// A 50px top bar, then one full-screen view. Every touch target is at least
// about 40 x 50 px; small things get extra hit slop.
struct Rect {
  int16_t x, y, w, h;
  bool hit(int px, int py, int slop = 0) const {
    return px >= x - slop && px < x + w + slop && py >= y - slop && py < y + h + slop;
  }
  int cx() const { return x + w / 2; }
  int cy() const { return y + h / 2; }
};

const Rect kPlay{4, 4, 66, 50};
const Rect kTempo{76, 4, 90, 50};
const Rect kChip{172, 4, 146, 50};
const Rect kMenu{324, 4, 152, 50};
constexpr int kBodyY = 60;
constexpr int kBodyH = 256;

enum View : uint8_t { V_PADS, V_NOTES, V_VEL, V_TRACK, V_SONG, V_FILES, V_TRACKS, V_INFO, V_KEY, V_STEP, V_TOOLS, V_VALUE, V_AUTO, V_MENU, V_NAME, V_BLE, V_ARP, V_RHYTHM };

// The wheel: twelve places, like a clock. It opens from the menu key; an item
// answers anywhere in its slice, out to the edge of the screen.
struct MenuItem {
  const char *name;
  const Icon *icon;
};
constexpr int kMenuItems = 12;
enum MenuId : uint8_t { M_PADS, M_NOTES, M_VEL, M_AUTO, M_TRACK, M_TOOLS, M_ARP, M_TRACKS, M_SONG, M_FILES, M_SETUP, M_UNDO };
const MenuItem kMenuTable[kMenuItems] = {
    {"pads", &kIcon_steps},   {"notes", &kIcon_notes},   {"velocity", &kIcon_velocity}, {"automate", &kIcon_auto},
    {"track", &kIcon_track},  {"tools", &kIcon_tools},   {"arp", &kIcon_arp},           {"tracks", &kIcon_tracks},
    {"song", &kIcon_song},    {"files", &kIcon_sd},      {"setup", &kIcon_setup},       {"undo", &kIcon_undo},
};
constexpr int kWheelX = 240, kWheelY = 160, kWheelR = 126, kWheelItem = 62, kWheelHub = 60;
constexpr int kMenuNone = -1, kMenuClose = -2;

// Page keys (steps 1-16, 17-32, 33-48, 49-64) down the right of pads/notes/velocity.
Rect pageRect(int i) { return {424, int16_t(kBodyY + i * 65), 52, 61}; }

// Pads: 4 x 4 beside the page column. Tracks: 4 x 4 across the full width.
Rect padRect(int i) { return {int16_t(6 + (i % 4) * 104), int16_t(kBodyY + (i / 4) * 66), 96, 58}; }
// Tracks page: 16 cells, then what a tap on one does.
Rect trackRect(int i) { return {int16_t(6 + (i % 4) * 119), int16_t(kBodyY + (i / 4) * 51), 111, 47}; }
Rect trackModeRect(int i) { return {int16_t(6 + i * 119), 266, 111, 50}; }
enum TrackMode : uint8_t { TM_SELECT, TM_MUTE, TM_SOLO, TM_NAME };
// Name editor: the name, space and case keys, then four rows of ten.
constexpr int kNameLen = sizeof(TrackConfig::name) - 1;
const Rect kNameBox{6, kBodyY, 250, 46}, kNameSpace{262, kBodyY, 104, 46}, kNameCase{372, kBodyY, 102, 46};
const char *const kNameRows[4] = {"1234567890", "qwertyuiop", "asdfghjkl\b", "zxcvbnm-\n"};
Rect nameKeyRect(int row, int col) {
  return {int16_t(6 + col * 47), int16_t(kBodyY + 50 + row * 52), int16_t(row == 3 && col == 8 ? 92 : 45), 48};
}
Rect cell4(int i) { return {int16_t(6 + (i % 4) * 119), int16_t(kBodyY + (i / 4) * 66), 111, 58}; }

// Notes: key column plus 16 x 8 grid.
const Rect kKeys{6, kBodyY, 36, kBodyH};
constexpr int kGridX = 46, kGridY = kBodyY, kColW = 23, kRowH = 32, kRows = 8;

// Velocity and automation: lane keys, then 16 sliders.
Rect laneRect(int i) { return {int16_t(6 + i * 104), kBodyY, 96, 50}; }
constexpr int kVelY = kBodyY + 56;
Rect velRect(int i) { return {int16_t(8 + i * 26), kVelY, 22, 316 - kVelY}; }
constexpr int kVelTop = kVelY + 20, kVelBottom = 316 - 22;  // full and zero

// Automation lane setup: eight common controls, then big keys.
constexpr uint8_t kCcPresets[8] = {74, 71, 73, 72, 1, 10, 7, 91};
Rect autoKeyRect(int i) { return {int16_t(6 + i * 119), 192, 111, 124}; }
enum AutoKey : uint8_t { AK_CC, AK_SMOOTH, AK_CLEAR, AK_DONE };
constexpr int kArmLane = 100;  // s_armedAct while "clear lane" waits for a second tap

// Track page: five knobs, then five tall keys.
// A row of n knobs shares the width; each knob answers anywhere in its column.
constexpr int kKnobCy = kBodyY + 48;
int knobCx(int i, int n) { return 480 * (2 * i + 1) / (2 * n); }
int knobR(int n) { return n >= 6 ? 29 : 32; }
Rect keyRect(int i) { return {int16_t(6 + i * 79), 190, 74, 126}; }
enum Key : uint8_t { K_TYPE, K_KEY, K_SEND, K_MUTE, K_TOOLS, K_CLEAR };
constexpr int kKeyCount = 6;

// Key picker: 12 roots (6 x 2), 8 scales (4 x 2), done.
Rect rootRect(int i) { return {int16_t(6 + (i % 6) * 79), int16_t(kBodyY + (i / 6) * 50), 74, 46}; }
Rect scaleRect(int i) { return {int16_t(6 + (i % 4) * 119), int16_t(kBodyY + 106 + (i / 4) * 50), 113, 46}; }
const Rect kKeyDone{346, 272, 130, 44};

// Arp page: the rhythm with a key either side, eight orders, three knobs, two switches.
const Rect kArpPrev{6, kBodyY, 56, 62}, kArpBox{68, kBodyY, 344, 62}, kArpNext{418, kBodyY, 56, 62};
Rect orderRect(int i) { return {int16_t(6 + (i % 4) * 119), int16_t(128 + (i / 4) * 50), 111, 46}; }
constexpr int kArpKnobTop = 230, kArpKnobCy = 264, kArpKnobR = 29;
int arpKnobCx(int i) { return 44 + i * 84; }
Rect arpKeyRect(int i) { return {int16_t(262 + i * 110), 230, 104, 86}; }
// Rhythm library: eight groups, then the twelve in the open one.
Rect groupRect(int i) { return {int16_t(6 + i * 59), kBodyY, 55, 46}; }
Rect rhythmRect(int i) { return {int16_t(6 + (i % 4) * 119), int16_t(112 + (i / 4) * 52), 111, 48}; }
const Rect kRhythmOff{6, 270, 111, 46}, kRhythmDone{363, 270, 111, 46};

// Files: 4 x 4 slots and a side column (card, save, load, about).
Rect slotRect(int i) { return {int16_t(6 + (i % 4) * 87), int16_t(kBodyY + (i / 4) * 66), 79, 58}; }
Rect sideRect(int i) { return {354, int16_t(kBodyY + i * 66), 120, 58}; }

// Song: 16 pattern pads (8 x 2), the chain strip, then six action keys.
Rect patRect(int i) { return {int16_t(6 + (i % 8) * 59), int16_t(kBodyY + (i / 8) * 60), 55, 54}; }
constexpr int kChainY = kBodyY + 124, kChainH = 52, kChainVisible = 8;
Rect chainRect(int k) { return {int16_t(6 + k * 59), kChainY, 55, kChainH}; }
Rect actRect(int i) { return {int16_t(6 + i * 59), int16_t(kChainY + kChainH + 12), 55, 68}; }
enum Act : uint8_t { A_MODE, A_ADD, A_REMOVE, A_DUP, A_COPY, A_PASTE, A_CLEAR, A_UNDO };
constexpr int kActs = 8;

// Bluetooth: found instruments on the left, the side column on the right.
Rect bleRect(int i) { return {6, int16_t(kBodyY + i * 66), 340, 58}; }

const Rect kDialog{20, 12, 440, 296};
const Rect kClockIn{32, 132, 98, 72};
const Rect kClockOut{138, 132, 98, 72};
const Rect kTheme{244, 132, 98, 72};
const Rect kMotion{350, 132, 98, 72};
const Rect kDialogUpdate{32, 244, 140, 52};
const Rect kDialogBle{180, 244, 152, 52};
const Rect kDialogClose{340, 244, 108, 52};

enum Field : uint8_t {
  F_CH, F_PGM, F_NOTE, F_LEN, F_RATE, F_SWING, F_BPM,  // track and project
  F_SNOTE, F_SVEL, F_SGATE, F_SCHANCE, F_SREP,       // the step being edited
  F_EHITS, F_EROT,                                   // euclidean generator
  F_CC,                                              // automation lane: control number
  F_GRATE, F_GOCT, F_GGATE,                          // arp: speed, octaves, note length
  F_NONE
};
struct KnobDef {
  Field field;
  const char *name;
  const Icon *icon;
  RGB color;
};
const KnobDef kTrackKnobs[6] = {
    {F_CH, "channel", &kIcon_channel, kBlue},  {F_PGM, "program", &kIcon_program, kGreen},
    {F_NOTE, "note", &kIcon_note, gfx::kWhite}, {F_LEN, "length", &kIcon_length, kOrange},
    {F_RATE, "rate", &kIcon_tempo, kYellow},   {F_SWING, "swing", &kIcon_swing, kPink},
};
const KnobDef kStepKnobs[5] = {
    {F_SNOTE, "note", &kIcon_note, gfx::kWhite}, {F_SVEL, "velocity", &kIcon_velocity, kBlue},
    {F_SGATE, "length", &kIcon_length, kOrange}, {F_SCHANCE, "chance", &kIcon_random, kGreen},
    {F_SREP, "repeat", &kIcon_double, kYellow},
};

const KnobDef kArpKnobs[3] = {
    {F_GRATE, "speed", &kIcon_tempo, kYellow}, {F_GOCT, "octaves", &kIcon_double, kBlue},
    {F_GGATE, "length", &kIcon_length, kOrange},
};

// Step editor: knobs, a display strip of the page, then big keys.
const Rect kStepPrev{6, 222, 92, 94}, kStepToggle{104, 222, 176, 94}, kStepNext{286, 222, 92, 94},
    kStepDone{384, 222, 92, 94};
constexpr int kStepStripY = 196;

// Tools: a display strip of every step, three knobs, then big keys.
constexpr int kToolStripY = kBodyY;
constexpr int kToolKnobCy = 180, kToolKnobR = 29;
int toolKnobCx(int i) { return 44 + i * 84; }
const Rect kToolRandom{262, 140, 104, 96}, kToolDouble{372, 140, 104, 96};
Rect toolKeyRect(int i) { return {int16_t(6 + i * 118), 246, 112, 70}; }
enum ToolKey : uint8_t { TK_LEFT, TK_RIGHT, TK_UNDO, TK_DONE };

// Value panel: one value, nothing else under the finger. Tempo always opens it;
// tapping any knob does too (a tap never changes a value by itself).
const Rect kValMinus{6, kBodyY, 112, 120}, kValBox{124, kBodyY, 232, 120}, kValPlus{362, kBodyY, 112, 120};
Rect valKeyRect(int i, int n) {
  const int w = (468 - (n - 1) * 6) / n;
  return {int16_t(6 + i * (w + 6)), 188, int16_t(w), 128};
}

constexpr int kKnobTop = kBodyY + 12;  // dead band between the top bar and the knobs
constexpr int kDragStart = 14;         // px before a press on a knob counts as a drag
constexpr uint32_t kGuardMs = 250;     // touches ignored just after the value panel opens or closes

constexpr uint32_t kFollowDelayMs = 4000;  // playhead page-follow resumes after this

// ---- State -------------------------------------------------------------------
Project *P = nullptr;
MidiOut *M = nullptr;

int s_sel = 0;
int s_pat = 0;         // pattern being edited
int s_chainSel = 0;    // selected chain entry
int s_chainScroll = 0; // first chain entry shown
struct PatternCopy {  // a whole pattern: steps and automation
  PatternData steps;
  PatternAuto autos;
  PatternChords chords;
  PatternGrooves grooves;
};
PatternCopy s_clip;
bool s_hasClip = false;
int s_page = 0;
uint32_t s_lastTouch = 0;
View s_view = V_PADS;
View s_returnView = V_PADS;
int s_noteTop = 64;
int s_slot = 0;
bool s_dirty = true;
int s_bgTrack = -1;
uint32_t s_lastStepCounter = 0;
bool s_lastUsb = false;
uint32_t s_armedAt = 0;  // clear / replace confirmation
bool s_armedSave = false;
int s_armedAct = -1;     // which song key is waiting for "sure?"
char s_status[32] = "";
int s_stepIdx = 0;  // step open in the step editor
int s_group = 0;    // rhythm library group on screen
int s_eucHits = 4, s_eucRot = 0;
// Undo history, oldest first. Entries below s_histPos hold the pattern as it
// was before an edit; going back swaps the entry with the pattern, so entries
// from s_histPos up hold what redo brings back.
constexpr int kHistory = 40;
struct HistoryEntry {
  int8_t pattern;
  PatternCopy copy;
};
HistoryEntry *s_hist = nullptr;  // PSRAM
int s_histPos = 0, s_histEnd = 0;
int s_trackMode = TM_SELECT;
char s_name[kNameLen + 1] = "";
bool s_nameUpper = true;
uint32_t s_recordAt = 0;  // record asked for; armed once playback is running
char s_toast[32] = "";
Field s_valField = F_BPM;  // value panel: what it edits, its value on opening, the view behind it
int s_valStart = 0;
View s_valReturn = V_PADS;
bool s_snapPending = false;  // take an undo snapshot before the next rebuild of the steps
uint32_t s_guardUntil = 0;
touch::Point s_finger{};   // last place touched; page transitions open from here

// ---- Motion -------------------------------------------------------------------
// Everything moves for a reason (a page opens, a step sounds, a beat passes),
// lasts under 300 ms, and can be switched off in setup. A touch always cuts a
// transition short, so nothing has to be waited for.
constexpr uint32_t kIrisMs = 260, kSlideMs = 200, kWheelMs = 280, kHitMs = 240, kPopMs = 180, kBeatMs = 200,
                   kToastMoveMs = 160;
int s_freeze = -1;          // test hook: percent to hold animations at
uint32_t s_wheelAt = 0;     // wheel opened
uint32_t s_hotAt = 0;       // highlighted wheel item changed
uint32_t s_hitAt = 0;       // the playhead reached a step that is on
uint32_t s_popAt = 0;       // a pad was tapped
uint32_t s_beatAt = 0;      // last beat while playing
int s_popStep = -1;

struct Transition {
  enum Kind : uint8_t { None, Iris, Slide } kind = None;
  uint16_t *from, *to;
  int x, y;  // iris centre
  int dir;   // slide: 1 = the new page comes from the right
  uint32_t t0;
} s_trans;

uint32_t s_phase[4];    // microseconds: backdrop copy, top bar, all drawing, push to the panel
uint32_t s_drawMs = 0;  // how long the last redraw took (debug report)
uint32_t s_taps[8];  // tap tempo
int s_tapCount = 0;
View s_menuFrom = V_PADS;  // the view the wheel opened over
int s_lane = 0;  // velocity page: 0 velocity, 1.. automation lanes
uint32_t s_evT = 0;  // when the touch being handled happened
uint32_t s_toastAt = 0;
constexpr uint32_t kToastMs = 1300, kHoldMs = 450;

enum Target : uint8_t { T_NONE, T_FIELD, T_PADS, T_GRID, T_KEYS, T_VEL, T_TRACKCELL, T_CHAIN, T_NUDGE, T_MENU, T_UNDO, T_PLAY, T_OTHER };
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
  bool kept = false;  // this gesture already has its undo snapshot
  int last = -1;
} s_press;

void applyTheme();
void undo();
void startField(Field f);
void previewStep(int i);
void openView(View v);
TrackConfig &cfg() { return P->cfg[s_sel]; }

bool motion() { return !P->motionOff; }
// Progress of something that began at `at`: 0 to 1, and 1 once it is over.
float progress(uint32_t at, uint32_t ms) {
  const uint32_t age = millis() - at;
  if (!motion() || !at) return 1.f;
  if (s_freeze >= 0) return s_freeze / 100.f;
  return age >= ms ? 1.f : float(age) / ms;
}
float easeOut(float t) { return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }
float easeBack(float t) {  // runs slightly past the end and settles
  const float u = t - 1.f;
  return 1.f + 2.4f * u * u * u + 1.4f * u * u;
}
TrackSeq &part() { return P->patterns[s_pat].tracks[s_sel]; }
Groove &arp() { return P->grooves[s_pat].t[s_sel]; }
bool arpOn() { return groove::active(arp(), cfg().type); }
uint8_t *autoLane(int lane) { return P->autos[s_pat].v[s_sel][lane]; }
int editLane() { return max(0, s_lane - 1); }  // the automation lane being edited
RGB trackColor() { return s_trackColors[s_sel]; }
int pageCount() { return (part().length + kPageSteps - 1) / kPageSteps; }
uint8_t keyRoot() { return P->keyRoot % 12; }
bool inKey(int n) { return inScale(n, keyRoot(), P->scale); }

// Notes shown by the grid, top row first: every note, or only the notes in
// the key. s_noteTop is always one of them; rows past note 0 get -1.
void gridRows(int out[kRows]) {
  int n = s_noteTop;
  for (int r = 0; r < kRows; ++r) {
    out[r] = n;
    do --n; while (n >= 0 && !inKey(n));
  }
}
// Nearest note in the key at or above (dir 1) / below (dir -1) n.
int snapToKey(int n, int dir) {
  for (int k = 0; k < 12; ++k) {
    const int m = n + k * dir;
    if (inKey(m)) return m;
  }
  return constrain(n, 0, 127);
}
// Move s_noteTop by `rows` notes of the key (positive = up), keeping the grid full.
int stepInKey(int n, int rows) {
  for (; rows > 0; --rows) {
    const int m = snapToKey(n + 1, 1);
    if (m > 127 || !inKey(m)) break;
    n = m;
  }
  for (; rows < 0; ++rows) {
    const int m = snapToKey(n - 1, -1);
    if (m < 0 || !inKey(m)) break;
    n = m;
  }
  return n;
}
int lowestTop() {  // smallest top that still fills every row
  int n = snapToKey(0, 1);
  return stepInKey(n, kRows - 1);
}
void clampNoteTop() {
  s_noteTop = snapToKey(constrain(s_noteTop, 0, 127), -1);
  if (!inKey(s_noteTop)) s_noteTop = snapToKey(s_noteTop, 1);
  s_noteTop = max(s_noteTop, lowestTop());
}

// Playhead of a track, but only when the pattern on screen is the one playing.
int8_t playPos(int track) { return seq::currentPattern() == s_pat ? seq::position(track) : -1; }
// The page behind any panel, editor or overlay: where "back" should lead.
View pageBehind(View v) {
  if (v == V_VALUE) v = s_valReturn;
  if (v == V_STEP || v == V_TRACKS || v == V_INFO || v == V_NAME || v == V_BLE) v = s_returnView;
  if (v == V_AUTO) v = V_VEL;
  if (v == V_RHYTHM) v = V_ARP;
  return v;
}

// The wheel's entry for a view.
int menuFor(View v) {
  if (v == V_VALUE) v = s_valReturn;
  if (v == V_STEP) v = s_returnView;
  switch (v) {
    case V_PADS: return M_PADS;
    case V_NOTES: return M_NOTES;
    case V_VEL: return s_lane ? M_AUTO : M_VEL;
    case V_AUTO: return M_AUTO;
    case V_TRACK: return M_TRACK;
    case V_TOOLS: return M_TOOLS;
    case V_KEY: return M_TRACK;
    case V_ARP: case V_RHYTHM: return M_ARP;
    case V_TRACKS: case V_NAME: return M_TRACKS;
    case V_SONG: return M_SONG;
    case V_FILES: return M_FILES;
    case V_INFO: case V_BLE: return M_SETUP;
    default: return kMenuNone;
  }
}

bool usesPages(View v) { return v == V_PADS || v == V_NOTES || v == V_VEL; }

void changed() {
  s_dirty = true;
  storage::markChanged();
}

bool armed(uint32_t now) { return s_armedAt && now - s_armedAt < 2000; }

void toast(const char *fmt, int a = 0, int b = 0) {
  snprintf(s_toast, sizeof(s_toast), fmt, a, b);
  s_toastAt = millis();
  s_dirty = true;
}

// Keep the current pattern so the next edit can be undone.
void grab(PatternCopy &to, int pattern) {
  memcpy(&to.steps, &P->patterns[pattern], sizeof(PatternData));
  memcpy(&to.autos, &P->autos[pattern], sizeof(PatternAuto));
  memcpy(&to.chords, &P->chords[pattern], sizeof(PatternChords));
  memcpy(&to.grooves, &P->grooves[pattern], sizeof(PatternGrooves));
}
void put(const PatternCopy &from, int pattern) {
  memcpy(&P->patterns[pattern], &from.steps, sizeof(PatternData));
  memcpy(&P->autos[pattern], &from.autos, sizeof(PatternAuto));
  memcpy(&P->chords[pattern], &from.chords, sizeof(PatternChords));
  memcpy(&P->grooves[pattern], &from.grooves, sizeof(PatternGrooves));
}

void snapshot() {
  if (s_histPos == kHistory) {  // full: forget the oldest
    memmove(&s_hist[0], &s_hist[1], sizeof(HistoryEntry) * (kHistory - 1));
    s_histPos--;
  }
  s_hist[s_histPos].pattern = int8_t(s_pat);
  grab(s_hist[s_histPos].copy, s_pat);
  s_histEnd = ++s_histPos;
  s_press.kept = true;
}
bool canUndo() { return s_histPos > 0; }

// Call before changing the pattern: one undo step per touch, however much it paints.
void keep() {
  if (!s_press.kept) snapshot();
}

// Hear a step of the current track, all its notes.
void previewStep(int i) {
  uint8_t notes[kVoices];
  const int n = stepNotes(*P, s_pat, s_sel, i, notes);
  for (int k = 0; k < n; ++k) seq::preview(cfg().channel, notes[k], part().steps[i].vel);
}

Step &editStep() { return P->patterns[s_pat].tracks[s_sel].steps[s_stepIdx]; }

// ---- Value model -------------------------------------------------------------
// The tools page's dials rewrite the track's steps, so they need an undo snapshot.
bool rebuildsSteps(Field f) {
  return f == F_EHITS || f == F_EROT ||
         (f == F_LEN && (s_view == V_TOOLS || (s_view == V_VALUE && s_valReturn == V_TOOLS)));
}

// Values that belong to the pattern, so undo covers them.
bool editsPattern(Field f) { return f == F_LEN || f == F_RATE || (f >= F_SNOTE && f <= F_SREP) || (f >= F_GRATE && f <= F_GGATE); }

int getValue(Field f) {
  const TrackConfig &t = cfg();
  const TrackSeq &q = part();
  switch (f) {
    case F_CH: return t.channel;
    case F_PGM: return t.program == kNoProgram ? -1 : t.program;
    case F_NOTE: return t.note;
    case F_LEN: return q.length;
    case F_RATE: return q.rate;
    case F_SWING: return P->swing;
    case F_BPM: return P->bpm;
    case F_SNOTE: return editStep().note;
    case F_SVEL: return editStep().vel;
    case F_SGATE: return editStep().gate;
    case F_SCHANCE: return 7 - stepChance(editStep());  // up = more likely
    case F_SREP: return stepRepeats(editStep());
    case F_EHITS: return s_eucHits;
    case F_EROT: return s_eucRot;
    case F_CC: return laneCc(*P, s_sel, editLane());
    case F_GRATE: return groove::rateIndex(arp());
    case F_GOCT: return groove::octaves(arp());
    case F_GGATE: return groove::gateIndex(arp());
    default: return 0;
  }
}

void setValue(Field f, int v) {
  TrackConfig &t = cfg();
  TrackSeq &q = part();
  const int old = getValue(f);
  if (v == old) return;
  if (s_snapPending && rebuildsSteps(f)) {
    snapshot();
    s_snapPending = false;
  } else if (!rebuildsSteps(f) && editsPattern(f)) {
    keep();
  }
  switch (f) {
    case F_CH: t.channel = constrain(v, 1, 16); break;
    case F_PGM: t.program = v < 0 ? kNoProgram : uint8_t(constrain(v, 0, 127)); break;
    case F_NOTE: {
      const uint8_t n = constrain(v, 0, 127);
      // On drum tracks the note is the sound, so every step in every pattern follows it.
      if (t.type == TrackType::Drum) {
        for (PatternData &d : P->patterns) {
          for (Step &s : d.tracks[s_sel].steps) s.note = n;
        }
      }
      t.note = n;
      break;
    }
    case F_LEN:
      q.length = constrain(v, 1, kSteps);
      s_page = constrain(s_page, 0, pageCount() - 1);
      break;
    case F_RATE: q.rate = constrain(v, 0, 3); break;
    case F_SWING: P->swing = constrain(v, 50, 75); break;
    case F_BPM:
      P->bpm = constrain(v, 40, 240);
      if (P->bpm != old) seq::setBpm(P->bpm);  // restarts the engine timer, so only on a real change
      break;
    case F_SNOTE: transposeStep(*P, s_pat, s_sel, s_stepIdx, constrain(v, 0, 127)); break;  // chords move as one
    case F_SVEL: editStep().vel = constrain(v, 1, 127); break;
    case F_SGATE: editStep().gate = constrain(v, 1, 96); break;
    case F_SCHANCE: setStepChance(editStep(), 7 - constrain(v, 0, 7)); break;
    case F_SREP: setStepRepeats(editStep(), constrain(v, 1, 4)); break;
    case F_EHITS: s_eucHits = constrain(v, 0, int(q.length)); break;
    case F_EROT: s_eucRot = constrain(v, 0, max(0, int(q.length) - 1)); break;
    case F_CC: {  // 120 and up are channel mode messages, not controls
      uint8_t &b = P->autoCc[s_sel][editLane()];
      b = uint8_t((b & 0x80) | constrain(v, 1, 119));
      break;
    }
    case F_GRATE: groove::setRateIndex(arp(), v); break;
    case F_GOCT: arp().octaves = uint8_t(constrain(v, 1, 4) - 1); break;
    case F_GGATE: arp().gate = uint8_t(constrain(v, 1, groove::kGateSteps)); break;
    default: return;
  }
  if (getValue(f) == old) return;
  if (rebuildsSteps(f)) {
    // Euclid: spread the hits as evenly as possible over the track, rotated.
    const int len = q.length;
    s_eucHits = min(s_eucHits, len);
    s_eucRot = min(s_eucRot, max(0, len - 1));
    for (int i = 0; i < len; ++i) {
      Step &st = q.steps[i];
      const int k = (i - s_eucRot + len) % len;
      const bool on = s_eucHits > 0 && (k * s_eucHits) % len < s_eucHits;
      if (on && !stepOn(st)) {
        if (st.vel == 0) st.vel = 100;
        if (st.gate == 0) st.gate = defaultGate(t.type);
        if (t.type == TrackType::Drum || st.note == 0) st.note = t.note;
      }
      setStepOn(st, on);
    }
  }
  changed();
  if (seq::playing()) return;
  if (f == F_NOTE) seq::preview(t.channel, t.note, 100);
  if (f == F_SNOTE || f == F_SVEL) previewStep(s_stepIdx);
}

// Larger step for the value panel's outer keys; 0 = none.
int bigStep(Field f) {
  switch (f) {
    case F_BPM: case F_PGM: case F_SVEL: case F_CC: return 10;
    case F_NOTE: case F_SNOTE: return 12;  // an octave
    case F_LEN: return 16;                 // a bar
    case F_SWING: return 5;
    case F_SGATE: return 6;
    case F_EHITS: case F_EROT: return 4;
    case F_GGATE: return 5;
    default: return 0;
  }
}

// Pixels of drag per unit; right or up increases.
int dragScale(Field f) {
  switch (f) {
    case F_BPM: return 4;
    case F_NOTE: case F_PGM: case F_LEN: return 5;
    case F_SWING: return 6;
    case F_RATE: case F_GRATE: case F_GOCT: return 24;
    case F_SNOTE: return 8;
    case F_SVEL: return 3;
    case F_SGATE: return 3;
    case F_SCHANCE: case F_SREP: return 22;
    case F_EHITS: case F_EROT: return 10;
    default: return 12;
  }
}

void sendProgramNow() {
  const TrackConfig &t = cfg();
  if (t.program == kNoProgram) return;
  seq::sendProgram(t.channel, t.program);
  snprintf(s_status, sizeof(s_status), "sent pgm %d", t.program + 1);
}

// ---- Drawing: shared ----------------------------------------------------------
void drawTopBar() {
  const bool playing = seq::playing();
  if (playing) {  // swells on each beat
    const float f = 1.f - easeOut(progress(s_beatAt, kBeatMs));
    if (f > 0.01f) gfx::circle(kPlay.cx(), kPlay.cy(), 22 + 6 * f, kHi, uint8_t(60 + 140 * f));
    gfx::circle(kPlay.cx(), kPlay.cy(), 22 + 2 * f, gfx::kWhite);
  }
  else gfx::glass(kPlay.cx() - 25, kPlay.y, 50, kPlay.h, 25);
  if (seq::recording()) {
    gfx::circle(kPlay.cx(), kPlay.cy(), 22, kRed);
    gfx::textCentered(kPlay.cx(), kPlay.cy() + 5, "rec", gfx::kWhite, kFontMid, 8);
  } else {
    gfx::iconCentered(playing ? kIcon_stop : kIcon_play, kPlay.cx() + (playing ? 0 : 1), kPlay.cy(),
                      playing ? gfx::kInk : gfx::kWhite);
  }

  const bool tempoActive = s_view == V_VALUE && s_valField == F_BPM;
  if (tempoActive) gfx::fill(kTempo.x, kTempo.y, kTempo.w, kTempo.h, 14, kHi, 235);
  else gfx::glass(kTempo.x, kTempo.y, kTempo.w, kTempo.h, 14);
  char buf[24];
  if (P->clockExt) {  // following MIDI clock: show the incoming tempo
    const uint16_t ext = seq::externalBpm();
    if (ext) snprintf(buf, sizeof(buf), "%d", ext);
    else snprintf(buf, sizeof(buf), "--");
  } else {
    snprintf(buf, sizeof(buf), "%d", P->bpm);
  }
  gfx::text(kTempo.x + 10, kTempo.y + 38, buf, tempoActive ? gfx::kInk : gfx::kWhite, kFontBig);
  gfx::text(kTempo.x + 10 + int(strlen(buf)) * 16 + 2, kTempo.y + 38, P->clockExt ? "ext" : "bpm",
            tempoActive ? gfx::kInk : (P->clockExt ? kHi : gfx::kGrey), kFontTiny);

  const TrackConfig &t = cfg();
  const View shown = s_view == V_VALUE ? s_valReturn : s_view;  // the panel sits over this view
  const bool chipActive = shown == V_TRACKS;
  if (chipActive) gfx::fill(kChip.x, kChip.y, kChip.w, kChip.h, 14, kHi, 235);
  else gfx::glass(kChip.x, kChip.y, kChip.w, kChip.h, 14);
  const RGB fg = chipActive ? gfx::kInk : gfx::kWhite;
  gfx::circle(kChip.x + 13, kChip.y + 18, 6, trackColor());
  gfx::text(kChip.x + 24, kChip.y + 23, t.name, fg, kFontMid);
  snprintf(buf, sizeof(buf), "pattern %d  ch %d", s_pat + 1, t.channel);
  gfx::text(kChip.x + 10, kChip.y + 41, buf, chipActive ? gfx::kInk : gfx::kGrey, kFontSmall);
  if (arpOn()) gfx::text(kChip.x + kChip.w - 22, kChip.y + 13, "arp", chipActive ? gfx::kInk : kHi, kFontTiny);  // why it plays more than its steps

  const int here = menuFor(s_view);
  gfx::glass(kMenu.x, kMenu.y, kMenu.w, kMenu.h, 14, 40);
  gfx::iconCentered(kIcon_menu, kMenu.x + 24, kMenu.cy(), gfx::kWhite);
  if (here >= 0) {
    gfx::iconCentered(*kMenuTable[here].icon, kMenu.x + 56, kMenu.cy(), kHi);
    gfx::text(kMenu.x + 76, kMenu.cy() + 5, kMenuTable[here].name, gfx::kWhite, kFontMid);
  }
  if (playing && storage::unsaved()) {  // would be lost if the power went now
    gfx::text(kMenu.x + kMenu.w - 44, kMenu.y + 13, "unsaved", kOrange, kFontTiny);
  }
}

void drawPages() {
  const int count = pageCount();
  const int8_t pos = playPos(s_sel);
  const int playPage = pos >= 0 ? pos / kPageSteps : -1;
  char buf[4];
  for (int i = 0; i < 4; ++i) {
    const Rect r = pageRect(i);
    const bool enabled = i < count;
    const bool active = i == s_page;
    if (active) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14, enabled ? 22 : 8, enabled ? 44 : 20, enabled ? 110 : 40);
    snprintf(buf, sizeof(buf), "%d", i + 1);
    const RGB fg = active ? gfx::kInk : (enabled ? gfx::kWhite : gfx::kGrey);
    gfx::textBoxCentered(r.cx(), r.cy() - 4, buf, fg, kFontPad, false);
    gfx::textCentered(r.cx(), r.y + r.h - 6, "bar", active ? gfx::kInk : gfx::kGrey, kFontTiny, 5);
    if (i == playPage) gfx::circle(r.x + r.w - 9, r.y + 9, 4, active ? gfx::kInk : kHi);
  }
}

// ---- Drawing: views -------------------------------------------------------------
void drawPads() {
  const TrackSeq &t = part();
  const bool lead = cfg().type != TrackType::Drum;
  const RGB c = trackColor();
  const int8_t pos = playPos(s_sel);
  char buf[8];
  for (int k = 0; k < kPageSteps; ++k) {
    const int i = s_page * kPageSteps + k;
    const Rect r = padRect(k);
    if (i >= t.length) {
      gfx::fill(r.x, r.y, r.w, r.h, 14, gfx::kWhite, 8);
      continue;
    }
    const Step &s = t.steps[i];
    const bool head = i == pos;
    // A pad flashes towards white and swells as it sounds, and when tapped.
    float f = 0;
    if (head && stepOn(s)) f = 1.f - easeOut(progress(s_hitAt, kHitMs));
    if (i == s_popStep) f = fmaxf(f, 1.f - easeOut(progress(s_popAt, kPopMs)));
    if (stepOn(s)) {
      const int g = int(lroundf(4 * f));
      gfx::fill(r.x - g, r.y - g, r.w + 2 * g, r.h + 2 * g, 14 + g, gfx::mix(c, gfx::kWhite, uint8_t(190 * f)),
                uint8_t(min(255, int(140 + s.vel * 105 / 127 + 115 * f))));
    } else {
      gfx::glass(r.x, r.y, r.w, r.h, 14, uint8_t(22 + 70 * f));
    }
    if (head) {
      gfx::fill(r.x - 3, r.y - 3, r.w + 6, 3, 1, kHi);
      gfx::fill(r.x - 3, r.y + r.h, r.w + 6, 3, 1, kHi);
      gfx::fill(r.x - 3, r.y, 3, r.h, 1, kHi);
      gfx::fill(r.x + r.w, r.y, 3, r.h, 1, kHi);
    }
    snprintf(buf, sizeof(buf), "%d", i + 1);
    gfx::textBoxCentered(r.cx(), r.cy(), buf, head && !stepOn(s) ? kHi : gfx::kWhite, kFontPad, stepOn(s));
    if (stepOn(s)) {
      if (lead) {
        noteName(s.note, buf, sizeof(buf));
        gfx::text(r.x + 8, r.y + 14, buf, gfx::kInk, kFontSmall);
        uint8_t notes[kVoices];
        const int more = stepNotes(*P, s_pat, s_sel, i, notes) - 1;
        if (more > 0) {
          snprintf(buf, sizeof(buf), "+%d", more);
          gfx::text(r.x + r.w - 20, r.y + 18, buf, gfx::kInk, kFontSmall);
        }
      }
      gfx::fill(r.x + 10, r.y + 5, (r.w - 20) * s.vel / 127, 2, 1, gfx::kInk, 120);  // velocity, top edge
      if (stepChance(s)) {
        snprintf(buf, sizeof(buf), "%d%%", chancePercent(stepChance(s)));
        gfx::text(r.x + 7, r.y + r.h - 6, buf, gfx::kInk, kFontTiny);
      }
      for (int h = 1; h < stepRepeats(s); ++h) gfx::circle(r.x + r.w - 8 - (h - 1) * 7, r.y + r.h - 9, 2.5f, gfx::kInk);
    }
    // Holding a pad opens the step editor; show it filling up.
    if (s_press.active && s_press.target == T_PADS && s_press.index == k && !s_press.dragged) {
      const uint32_t held = millis() - s_press.t0;
      if (held > 120) {
        const int w = int((r.w - 12) * min<uint32_t>(held - 120, kHoldMs - 120) / (kHoldMs - 120));
        gfx::fill(r.x + 6, r.y + r.h - 4, w, 3, 1, gfx::kWhite);
      }
    }
  }
}

bool isBlackKey(int n) {
  const int k = n % 12;
  return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

void drawNotes() {
  const TrackSeq &t = part();
  const RGB c = trackColor();
  const int8_t pos = playPos(s_sel);
  char buf[8];

  int rows[kRows];
  gridRows(rows);
  const bool keyed = P->scale != 0;
  auto isRoot = [&](int n) { return keyed ? (n - keyRoot() + 120) % 12 == 0 : n % 12 == 0; };

  // Key column: drag to scroll, tap to hear a note. In a key, roots are marked.
  gfx::glass(kKeys.x, kKeys.y, kKeys.w, kKeys.h, 12);
  for (int r = 0; r < kRows; ++r) {
    const int n = rows[r];
    if (n < 0) continue;
    const int y = kGridY + r * kRowH;
    if (keyed && isRoot(n)) gfx::fill(kKeys.x + 2, y + 2, kKeys.w - 4, kRowH - 4, 5, trackColor(), 90);
    else if (!keyed && isBlackKey(n)) gfx::fill(kKeys.x + 2, y + 2, kKeys.w - 4, kRowH - 4, 5, gfx::kInk, 150);
    noteName(uint8_t(n), buf, sizeof(buf));
    gfx::text(kKeys.x + 4, y + 20, buf, isRoot(n) ? gfx::kWhite : gfx::kGrey, kFontSmall);
  }

  const int gw = kPageSteps * kColW, gh = kRows * kRowH;
  gfx::glass(kGridX - 2, kGridY, gw + 4, gh, 12, 14, 40, 90);
  for (int r = 0; r < kRows; ++r) {
    const int n = rows[r];
    const int y = kGridY + r * kRowH;
    if (n < 0) {
      gfx::fill(kGridX, y, gw, kRowH, 0, gfx::kInk, 150);
      continue;
    }
    if (keyed ? isRoot(n) : isBlackKey(n)) gfx::fill(kGridX, y, gw, kRowH, 0, keyed ? gfx::kWhite : gfx::kInk, keyed ? 14 : 70);
    if (r > 0) gfx::fill(kGridX, y, gw, 1, 0, gfx::kWhite, isRoot(rows[r - 1]) ? 50 : 16);
  }
  for (int k = 1; k < kPageSteps; ++k) {
    gfx::fill(kGridX + k * kColW, kGridY, 1, gh, 0, gfx::kWhite, k % 4 == 0 ? 60 : 18);
  }
  for (int k = 0; k < kPageSteps; ++k) {
    const int i = s_page * kPageSteps + k;
    const int x = kGridX + k * kColW;
    if (i >= t.length) {
      gfx::fill(x, kGridY, kColW, gh, 0, gfx::kInk, 150);
      continue;
    }
    if (i == pos) gfx::fill(x, kGridY, kColW, gh, 0, kHi, 60);
    const Step &s = t.steps[i];
    if (!stepOn(s)) continue;
    uint8_t notes[kVoices];
    const int count = stepNotes(*P, s_pat, s_sel, i, notes);
    for (int v = 0; v < count; ++v) {
      const int note = notes[v];
      int row = -1;
      for (int r = 0; r < kRows; ++r) {
        if (rows[r] >= 0 && rows[r] <= note) {  // first row at or below the note
          row = r;
          break;
        }
      }
      if (note > rows[0]) gfx::fill(x + 4, kGridY + 2, kColW - 8, 4, 2, c, 255);  // note above the view
      else if (row < 0) gfx::fill(x + 4, kGridY + gh - 6, kColW - 8, 4, 2, c, 255);  // below
      else if (rows[row] == note)
        gfx::fill(x + 2, kGridY + row * kRowH + 3, kColW - 4, kRowH - 6, 6, c, uint8_t(150 + s.vel * 105 / 127));
      else  // out of key: outlined, on the row below it
        gfx::fill(x + 6, kGridY + row * kRowH + 3, kColW - 12, kRowH - 6, 6, c, 90);
    }
  }
}

void laneName(int lane, char *buf, int len) {
  const int cc = laneCc(*P, s_sel, lane);
  const char *name = ccName(cc);
  if (name) snprintf(buf, len, "%s", name);
  else snprintf(buf, len, "cc %d", cc);
}

// Velocity, or an automation lane: filled bars are points, faint ones the
// value in force between them (held, or sliding on a smooth lane).
void drawVelocity() {
  const TrackSeq &t = part();
  const RGB c = trackColor();
  const int8_t pos = playPos(s_sel);
  char buf[12];
  for (int i = 0; i < 4; ++i) {
    const Rect r = laneRect(i);
    const bool on = i == s_lane;
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    const RGB fg = on ? gfx::kInk : gfx::kWhite;
    if (i == 3) {
      gfx::textCentered(r.cx(), r.cy() + 5, "setup", s_lane ? gfx::kWhite : gfx::kGrey, kFontMid, 8);
      continue;
    }
    if (i == 0) snprintf(buf, sizeof(buf), "velocity");
    else laneName(i - 1, buf, sizeof(buf));
    gfx::textCentered(r.cx(), r.cy() + 5, buf, fg, kFontMid, 8);
    bool used = false;
    if (i) for (int k = 0; k < t.length; ++k) used |= autoLane(i - 1)[k] != 0;
    if (used) gfx::circle(r.x + r.w - 10, r.y + 10, 3, on ? gfx::kInk : c);
  }

  const uint8_t *lane = s_lane ? autoLane(s_lane - 1) : nullptr;
  const bool smooth = lane && laneSmooth(*P, s_sel, s_lane - 1);
  for (int k = 0; k < kPageSteps; ++k) {
    const int i = s_page * kPageSteps + k;
    const Rect r = velRect(k);
    if (i >= t.length) {
      gfx::fill(r.x, r.y, r.w, r.h, 9, gfx::kWhite, 8);
      continue;
    }
    const bool strong = lane ? lane[i] != 0 : stepOn(t.steps[i]);
    const int v = lane ? autoValue(lane, t.length, i, smooth) : t.steps[i].vel;
    gfx::glass(r.x, r.y, r.w, r.h, 9);
    if (v >= 0) {
      const int fh = (kVelBottom - kVelTop) * v / 127;
      gfx::fill(r.x + 4, kVelBottom - fh, r.w - 8, fh + 4, 5, strong ? c : gfx::kWhite, strong ? 235 : 40);
    }
    if (v >= 0) snprintf(buf, sizeof(buf), "%d", v);
    else snprintf(buf, sizeof(buf), "-");
    gfx::textCentered(r.cx(), r.y + 14, buf, strong ? gfx::kWhite : gfx::kGrey, kFontTiny, 5);
    snprintf(buf, sizeof(buf), "%d", i + 1);
    gfx::textCentered(r.cx(), r.y + r.h - 6, buf, k % 4 == 0 ? gfx::kWhite : gfx::kGrey, kFontTiny, 5);
    if (i == pos) gfx::fill(r.x, r.y + r.h - 3, r.w, 3, 1, kHi);
  }
}

// A dial: value arc in the knob's colour, the value in the middle, then icon
// and name below (labels = false leaves just the name).
void drawDial(int cx, int cy, int r, const KnobDef &k, int value, int lo, int hi, const char *valueText,
              bool labels = true, bool enabled = true) {
  const bool active = s_press.active && s_press.field == k.field;
  gfx::circle(cx, cy, r - 7, active ? kHi : gfx::kWhite, active ? 90 : 24);
  gfx::arc(cx, cy, r, 5, -135, 135, gfx::kWhite, 40);
  const float frac = hi > lo ? float(value - lo) / (hi - lo) : 0.f;
  if (enabled && value >= lo) gfx::arc(cx, cy, r, 5, -135, -135 + 270.f * frac, k.color, 255);
  gfx::textCentered(cx, cy + 6, valueText, enabled ? gfx::kWhite : gfx::kGrey, kFontMid, 8);
  if (labels) {
    gfx::iconCentered(*k.icon, cx, cy + 50, gfx::kGrey);
    gfx::textCentered(cx, cy + 74, k.name, gfx::kGrey, kFontSmall, 6);
  } else {
    gfx::textCentered(cx, cy + r + 18, k.name, gfx::kGrey, kFontSmall, 6);
  }
}

void drawKnob(int i, int n, const KnobDef &k, int value, int lo, int hi, const char *valueText, bool enabled = true) {
  drawDial(knobCx(i, n), kKnobCy, knobR(n), k, value, lo, hi, valueText, true, enabled);
}

// A big key with an icon and a label; lit keys are filled.
void drawBigKey(const Rect &r, const Icon &ic, const char *label, bool lit, RGB litColor, bool enabled = true) {
  if (lit) gfx::fill(r.x, r.y, r.w, r.h, 16, litColor, 235);
  else gfx::glass(r.x, r.y, r.w, r.h, 16);
  const RGB fg = lit ? gfx::kInk : (enabled ? gfx::kWhite : gfx::kGrey);
  gfx::iconCentered(ic, r.cx(), r.cy() - 12, fg, enabled ? 255 : 70);
  gfx::textCentered(r.cx(), r.cy() + 24, label, fg, kFontMid, 8);
}

// Every step of the current track as a small strip (display only; too small to touch).
void drawStepStrip(int y, int rows, int first, int count, int mark) {
  const TrackSeq &t = part();
  const RGB c = trackColor();
  const int8_t pos = playPos(s_sel);
  for (int k = 0; k < count; ++k) {
    const int i = first + k;
    const int x = 6 + (k % 16) * 29, yy = y + (k / 16) * 22;
    const int h = rows > 1 ? 18 : 16;
    if (i >= t.length) gfx::fill(x, yy, 26, h, 4, gfx::kWhite, 14);
    else if (stepOn(t.steps[i])) gfx::fill(x, yy, 26, h, 4, c, 235);
    else gfx::fill(x, yy, 26, h, 4, gfx::kWhite, k % 4 == 0 ? 40 : 24);
    if (i == mark) gfx::fill(x, yy + h + 1, 26, 2, 1, gfx::kWhite);
    if (i == pos) gfx::fill(x + 9, yy + h / 2 - 2, 8, 4, 2, kHi);
  }
}

void drawKey(int i, const Icon &ic, const char *label, bool lit, RGB litColor, bool enabled = true) {
  const Rect r = keyRect(i);
  if (lit) gfx::fill(r.x, r.y, r.w, r.h, 16, litColor, 235);
  else gfx::glass(r.x, r.y, r.w, r.h, 16);
  const RGB fg = lit ? gfx::kInk : gfx::kWhite;
  gfx::iconCentered(ic, r.cx(), r.y + 46, fg, enabled ? 255 : 70);
  gfx::textCentered(r.cx(), r.y + r.h - 30, label, enabled ? fg : gfx::kGrey, kFontMid, 8);
}

void drawTrackPage() {
  const TrackConfig &t = cfg();
  const TrackSeq &q = part();
  const uint32_t now = millis();
  char buf[16];
  snprintf(buf, sizeof(buf), "%d", t.channel);
  drawKnob(0, 6, kTrackKnobs[0], t.channel, 1, 16, buf);
  if (t.program == kNoProgram) snprintf(buf, sizeof(buf), "off");
  else snprintf(buf, sizeof(buf), "%d", t.program + 1);
  drawKnob(1, 6, kTrackKnobs[1], t.program == kNoProgram ? -1 : t.program, 0, 127, buf);
  noteName(t.note, buf, sizeof(buf));
  drawKnob(2, 6, kTrackKnobs[2], t.note, 0, 127, buf);
  snprintf(buf, sizeof(buf), "%d", q.length);
  drawKnob(3, 6, kTrackKnobs[3], q.length, 1, kSteps, buf);
  drawKnob(4, 6, kTrackKnobs[4], q.rate, 0, 3, rateName(q.rate));
  snprintf(buf, sizeof(buf), "%d%%", P->swing);
  drawKnob(5, 6, kTrackKnobs[5], P->swing, 50, 75, buf);

  static const Icon *const kTypeIcon[3] = {&kIcon_drum, &kIcon_lead, &kIcon_tracks};
  static const char *const kTypeName[3] = {"drum", "lead", "chord"};
  drawKey(K_TYPE, *kTypeIcon[int(t.type) % 3], kTypeName[int(t.type) % 3], false, gfx::kWhite);
  drawKey(K_TOOLS, kIcon_tools, "tools", false, gfx::kWhite);
  {
    const Rect r = keyRect(K_KEY);
    gfx::glass(r.x, r.y, r.w, r.h, 16);
    if (P->scale) {
      noteName(uint8_t(keyRoot() + 60), buf, sizeof(buf));
      buf[strlen(buf) - 1] = 0;  // "C4" -> "C"
    } else {
      snprintf(buf, sizeof(buf), "off");
    }
    gfx::textBoxCentered(r.cx(), r.y + 46, buf, P->scale ? gfx::kWhite : gfx::kGrey, kFontLarge, false);
    gfx::textCentered(r.cx(), r.y + r.h - 30, P->scale ? scaleName(P->scale) : "chrom", gfx::kWhite, kFontSmall, 6);
    gfx::textCentered(r.cx(), r.y + r.h - 12, "key", gfx::kGrey, kFontSmall, 6);
  }
  if (t.program == kNoProgram) snprintf(buf, sizeof(buf), "pgm");
  else snprintf(buf, sizeof(buf), "pgm %d", t.program + 1);
  drawKey(K_SEND, kIcon_send, buf, false, gfx::kWhite, t.program != kNoProgram);
  drawKey(K_MUTE, t.muted ? kIcon_mute : kIcon_unmute, t.muted ? "muted" : "mute", t.muted, kRed);
  const bool clearArmed = armed(now) && !s_armedSave;
  drawKey(K_CLEAR, kIcon_clear, clearArmed ? "sure?" : "clear", clearArmed, kRed);
}

void drawStepEditor() {
  const Step &s = editStep();
  const bool lead = cfg().type != TrackType::Drum;
  char buf[16];
  noteName(s.note, buf, sizeof(buf));
  drawKnob(0, 5, kStepKnobs[0], s.note, 0, 127, buf, lead);
  snprintf(buf, sizeof(buf), "%d", s.vel);
  drawKnob(1, 5, kStepKnobs[1], s.vel, 1, 127, buf);
  snprintf(buf, sizeof(buf), "%d%%", s.gate * 100 / kTicksPer16th);
  drawKnob(2, 5, kStepKnobs[2], s.gate, 1, 96, buf);
  snprintf(buf, sizeof(buf), "%d%%", chancePercent(stepChance(s)));
  drawKnob(3, 5, kStepKnobs[3], 7 - stepChance(s), 0, 7, buf);
  snprintf(buf, sizeof(buf), "%dx", stepRepeats(s));
  drawKnob(4, 5, kStepKnobs[4], stepRepeats(s), 1, 4, buf);

  const int page = s_stepIdx / kPageSteps;
  drawStepStrip(kStepStripY, 1, page * kPageSteps, kPageSteps, s_stepIdx);

  const int len = part().length;
  drawBigKey(kStepPrev, kIcon_left, "prev", false, gfx::kWhite, s_stepIdx > 0);
  drawBigKey(kStepNext, kIcon_right, "next", false, gfx::kWhite, s_stepIdx < len - 1);
  {
    const Rect &r = kStepToggle;
    const bool on = stepOn(s);
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 16, trackColor(), 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 16);
    snprintf(buf, sizeof(buf), "%d", s_stepIdx + 1);
    gfx::textBoxCentered(r.cx(), r.cy() - 10, buf, gfx::kWhite, kFontPad, on);
    gfx::textCentered(r.cx(), r.y + r.h - 12, on ? "step on" : "step off", on ? gfx::kInk : gfx::kGrey, kFontMid, 8);
  }
  drawBigKey(kStepDone, kIcon_steps, "done", true, gfx::kWhite);
}

void drawTools() {
  const TrackSeq &q = part();
  const TrackConfig &t = cfg();
  char buf[24];
  drawStepStrip(kToolStripY, 4, 0, kSteps, -1);

  snprintf(buf, sizeof(buf), "%d", q.length);
  drawDial(toolKnobCx(0), kToolKnobCy, kToolKnobR, kTrackKnobs[3], q.length, 1, kSteps, buf, false);
  const KnobDef hits{F_EHITS, "hits", &kIcon_euclid, kGreen}, rot{F_EROT, "rotate", &kIcon_euclid, kBlue};
  snprintf(buf, sizeof(buf), "%d", s_eucHits);
  drawDial(toolKnobCx(1), kToolKnobCy, kToolKnobR, hits, s_eucHits, 0, q.length, buf, false);
  snprintf(buf, sizeof(buf), "%d", s_eucRot);
  drawDial(toolKnobCx(2), kToolKnobCy, kToolKnobR, rot, s_eucRot, 0, max(1, q.length - 1), buf, false);

  drawBigKey(kToolRandom, kIcon_random, "random", false, gfx::kWhite);
  drawBigKey(kToolDouble, kIcon_double, "double", false, gfx::kWhite, q.length * 2 <= kSteps);
  (void)t;

  drawBigKey(toolKeyRect(TK_LEFT), kIcon_left, "shift", false, gfx::kWhite);
  drawBigKey(toolKeyRect(TK_RIGHT), kIcon_right, "shift", false, gfx::kWhite);
  drawBigKey(toolKeyRect(TK_UNDO), kIcon_undo, "undo", false, gfx::kWhite, canUndo());
  drawBigKey(toolKeyRect(TK_DONE), kIcon_track, "done", true, gfx::kWhite);
}

void drawTracks() {
  char buf[24];
  const uint16_t solo = seq::solo();
  for (int i = 0; i < kTracks; ++i) {
    const Rect r = trackRect(i);
    const TrackConfig &t = P->cfg[i];
    const TrackSeq &q = P->patterns[s_pat].tracks[i];
    const RGB c = s_trackColors[i];
    const bool sel = i == s_sel, soloed = solo & (1u << i);
    const bool quiet = t.muted || (solo && !soloed);
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    const RGB fg = sel ? gfx::kInk : (quiet ? gfx::kGrey : gfx::kWhite);
    const int8_t pos = playPos(i);
    const bool hit = pos >= 0 && stepOn(q.steps[pos]) && !quiet;
    if (quiet) gfx::ring(r.x + 18, r.y + 16, 7, 2, c);
    else gfx::circle(r.x + 18, r.y + 16, 7, c);
    if (hit) gfx::ring(r.x + 18, r.y + 16, 11, 2, sel ? gfx::kInk : gfx::kWhite);
    gfx::text(r.x + 34, r.y + 21, t.name, fg, kFontMid);
    if (t.muted || soloed) {
      gfx::text(r.x + 12, r.y + 40, t.muted ? "muted" : "solo", sel ? gfx::kInk : (t.muted ? kRed : kYellow), kFontSmall);
    } else {
      snprintf(buf, sizeof(buf), "ch %d  %s  %d", t.channel, rateName(q.rate), q.length);
      gfx::text(r.x + 12, r.y + 40, buf, sel ? gfx::kInk : gfx::kGrey, kFontSmall);
    }
  }
  static const char *const kModes[4] = {"select", "mute", "solo", "rename"};
  for (int i = 0; i < 4; ++i) {
    const Rect r = trackModeRect(i);
    const bool on = i == s_trackMode;
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 14, i == TM_MUTE ? kRed : (i == TM_SOLO ? kYellow : gfx::kWhite), 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14, 40);
    gfx::textCentered(r.cx(), r.cy() + 5, kModes[i], on ? gfx::kInk : gfx::kWhite, kFontMid, 8);
  }
}

char nameChar(char c) { return s_nameUpper && c >= 'a' && c <= 'z' ? char(c - 32) : c; }

void drawName() {
  gfx::glass(kNameBox.x, kNameBox.y, kNameBox.w, kNameBox.h, 14, 40);
  gfx::circle(kNameBox.x + 18, kNameBox.cy(), 7, trackColor());
  gfx::text(kNameBox.x + 36, kNameBox.cy() + 8, s_name, gfx::kWhite, kFontLarge);
  const int n = strlen(s_name);
  if (n < kNameLen) gfx::fill(kNameBox.x + 37 + n * 12, kNameBox.cy() + 10, 10, 2, 1, kHi);
  gfx::glass(kNameSpace.x, kNameSpace.y, kNameSpace.w, kNameSpace.h, 14);
  gfx::textCentered(kNameSpace.cx(), kNameSpace.cy() + 5, "space", gfx::kWhite, kFontMid, 8);
  gfx::glass(kNameCase.x, kNameCase.y, kNameCase.w, kNameCase.h, 14);
  gfx::textCentered(kNameCase.cx(), kNameCase.cy() + 5, s_nameUpper ? "ABC" : "abc", gfx::kWhite, kFontMid, 8);
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; kNameRows[row][col]; ++col) {
      const Rect r = nameKeyRect(row, col);
      const char c = kNameRows[row][col];
      if (c == '\n') {
        gfx::fill(r.x, r.y, r.w, r.h, 12, gfx::kWhite, 235);
        gfx::textCentered(r.cx(), r.cy() + 5, "done", gfx::kInk, kFontMid, 8);
        continue;
      }
      gfx::glass(r.x, r.y, r.w, r.h, 12);
      if (c == '\b') {
        gfx::iconCentered(kIcon_left, r.cx(), r.cy(), gfx::kWhite);
        continue;
      }
      const char label[2] = {nameChar(c), 0};
      gfx::textCentered(r.cx(), r.cy() + 8, label, gfx::kWhite, kFontLarge, 12);
    }
  }
}

void keepChainVisible(int entry) {
  if (entry < s_chainScroll) s_chainScroll = entry;
  if (entry >= s_chainScroll + kChainVisible) s_chainScroll = entry - kChainVisible + 1;
  s_chainScroll = constrain(s_chainScroll, 0, max(0, int(P->chainLen) - kChainVisible));
}

void drawSong() {
  const uint32_t now = millis();
  const bool playing = seq::playing();
  const int playingPat = playing ? seq::currentPattern() : -1;
  const int queued = playing ? seq::queuedPattern() : -1;
  char buf[8];

  for (int i = 0; i < kPatterns; ++i) {
    const Rect r = patRect(i);
    const bool sel = i == s_pat;
    const bool empty = patternEmpty(*P, i);
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 12, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 12, empty ? 12 : 30);
    if (i == playingPat) gfx::ring(r.x + r.w - 10, r.y + 10, 5, 2, sel ? gfx::kInk : kHi);  // playing now
    if (i == queued) gfx::ring(r.x + r.w - 10, r.y + 10, 5, 2, sel ? gfx::kInk : gfx::kWhite);  // up next
    if (i == playingPat) gfx::circle(r.x + r.w - 10, r.y + 10, 3, sel ? gfx::kInk : kHi);
    snprintf(buf, sizeof(buf), "%d", i + 1);
    gfx::textBoxCentered(r.cx(), r.cy(), buf, sel ? gfx::kInk : (empty ? gfx::kGrey : gfx::kWhite), kFontPad, false);
  }

  // Chain strip: the song, in order. Drag sideways to scroll.
  const int playEntry = playing && P->songMode ? seq::chainPosition() : -1;
  for (int k = 0; k < kChainVisible; ++k) {
    const int e = s_chainScroll + k;
    const Rect r = chainRect(k);
    if (e >= P->chainLen) {
      gfx::fill(r.x, r.y, r.w, r.h, 10, gfx::kWhite, 8);
      continue;
    }
    const bool sel = e == s_chainSel;
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 10, gfx::kWhite, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 10, 30);
    const RGB fg = sel ? gfx::kInk : gfx::kWhite;
    snprintf(buf, sizeof(buf), "%d", e + 1);
    gfx::text(r.x + 5, r.y + 12, buf, sel ? gfx::kInk : gfx::kGrey, kFontTiny);
    snprintf(buf, sizeof(buf), "P%d", P->chain[e] + 1);
    gfx::textCentered(r.cx(), r.cy() + 10, buf, fg, kFontLarge, 12);
    if (e == playEntry) gfx::fill(r.x + 4, r.y + r.h - 4, r.w - 8, 3, 1, kHi);
  }
  if (P->chainLen > kChainVisible) {  // scroll position
    const int w = 470 * kChainVisible / P->chainLen;
    const int x = 6 + (470 - w) * s_chainScroll / (P->chainLen - kChainVisible);
    gfx::fill(6, kChainY + kChainH + 4, 470, 3, 1, gfx::kWhite, 30);
    gfx::fill(x, kChainY + kChainH + 4, w, 3, 1, gfx::kWhite, 200);
  }

  const bool pasteArmed = armed(now) && s_armedAct == A_PASTE;
  const bool clearArmed = armed(now) && s_armedAct == A_CLEAR;
  struct A { const Icon *icon; const char *label; bool lit; RGB color; bool enabled; };
  const A acts[kActs] = {
      {P->songMode ? &kIcon_chain : &kIcon_loop, P->songMode ? "song" : "loop", bool(P->songMode), kHi, true},
      {&kIcon_add, "add", false, gfx::kWhite, P->chainLen < kChainMax},
      {&kIcon_remove, "remove", false, gfx::kWhite, P->chainLen > 1},
      {&kIcon_dup, "dup", false, gfx::kWhite, true},
      {&kIcon_copy, "copy", false, gfx::kWhite, true},
      {&kIcon_paste, pasteArmed ? "sure?" : "paste", pasteArmed, kRed, s_hasClip},
      {&kIcon_clear, clearArmed ? "sure?" : "clear", clearArmed, kRed, !patternEmpty(*P, s_pat)},
      {&kIcon_undo, "undo", false, gfx::kWhite, canUndo()},
  };
  for (int i = 0; i < kActs; ++i) {
    const Rect r = actRect(i);
    if (acts[i].lit) gfx::fill(r.x, r.y, r.w, r.h, 14, acts[i].color, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    const RGB fg = acts[i].lit ? gfx::kInk : (acts[i].enabled ? gfx::kWhite : gfx::kGrey);
    gfx::iconCentered(*acts[i].icon, r.cx(), r.y + 24, fg, acts[i].enabled ? 255 : 70);
    gfx::textCentered(r.cx(), r.y + r.h - 12, acts[i].label, fg, kFontMid, 8);
  }
}

void drawKeyPicker() {
  char buf[8];
  for (int i = 0; i < 12; ++i) {
    const Rect r = rootRect(i);
    const bool sel = P->scale && i == keyRoot();
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 12, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 12);
    noteName(uint8_t(60 + i), buf, sizeof(buf));
    buf[strlen(buf) - 1] = 0;
    gfx::textBoxCentered(r.cx(), r.cy(), buf, sel ? gfx::kInk : gfx::kWhite, kFontLarge, false);
  }
  for (int i = 0; i < kScales; ++i) {
    const Rect r = scaleRect(i);
    const bool sel = i == P->scale;
    if (sel) gfx::fill(r.x, r.y, r.w, r.h, 12, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 12);
    gfx::textCentered(r.cx(), r.cy() + 5, i == 0 ? "off" : scaleName(i), sel ? gfx::kInk : gfx::kWhite, kFontMid, 8);
  }
  char line[40];
  if (P->scale) {
    noteName(uint8_t(60 + keyRoot()), buf, sizeof(buf));
    buf[strlen(buf) - 1] = 0;
    snprintf(line, sizeof(line), "grid in %s %s", buf, scaleName(P->scale));
  } else {
    snprintf(line, sizeof(line), "grid shows every note");
  }
  gfx::text(10, kKeyDone.cy() + 5, line, gfx::kGrey, kFontMid);
  gfx::fill(kKeyDone.x, kKeyDone.y, kKeyDone.w, kKeyDone.h, 14, gfx::kWhite, 235);
  gfx::textCentered(kKeyDone.cx(), kKeyDone.cy() + 5, "done", gfx::kInk, kFontMid, 8);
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
    gfx::textBoxCentered(r.cx(), r.cy(), buf, fg, kFontPad, false);
    if (used) gfx::circle(r.x + r.w - 10, r.y + 10, 4, sel ? gfx::kInk : kHi);
  }

  Rect r = sideRect(0);
  gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_sd, r.x + 10, r.y + 10, sd ? kHi : gfx::kGrey);
  gfx::text(r.x + 40, r.y + 26, sd ? "card ok" : "no card", sd ? gfx::kWhite : gfx::kGrey, kFontSmall);
  gfx::text(r.x + 10, r.y + 48, s_status[0] ? s_status : (storage::unsaved() ? "edits not saved yet" : "edits saved"),
            gfx::kGrey, kFontTiny);

  const bool saveArmed = armed(now) && s_armedSave;
  r = sideRect(1);
  if (saveArmed) gfx::fill(r.x, r.y, r.w, r.h, 14, kRed, 235);
  else gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_save, r.x + 12, r.cy() - 11, saveArmed ? gfx::kInk : gfx::kWhite, sd ? 255 : 70);
  gfx::text(r.x + 42, r.cy() + 5, saveArmed ? "replace?" : "save",
            saveArmed ? gfx::kInk : (sd ? gfx::kWhite : gfx::kGrey), kFontMid);

  const bool canLoad = sd && sdcard::slotUsed(s_slot);
  r = sideRect(2);
  gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_load, r.x + 12, r.cy() - 11, gfx::kWhite, canLoad ? 255 : 70);
  gfx::text(r.x + 42, r.cy() + 5, "load", canLoad ? gfx::kWhite : gfx::kGrey, kFontMid);

  r = sideRect(3);
  gfx::glass(r.x, r.y, r.w, r.h, 14);
  gfx::icon(kIcon_info, r.x + 12, r.cy() - 11, gfx::kWhite);
  gfx::text(r.x + 42, r.cy() + 5, "setup", gfx::kWhite, kFontMid);
}

KnobDef valueDef(Field f) {
  for (const KnobDef &k : kTrackKnobs) if (k.field == f) return k;
  for (const KnobDef &k : kStepKnobs) if (k.field == f) return k;
  for (const KnobDef &k : kArpKnobs) if (k.field == f) return k;
  if (f == F_EHITS) return {f, "hits", &kIcon_euclid, kGreen};
  if (f == F_EROT) return {f, "rotate", &kIcon_euclid, kBlue};
  if (f == F_CC) return {f, "control number", &kIcon_channel, kBlue};
  return {F_BPM, "tempo", &kIcon_tempo, gfx::kWhite};
}

void valueRange(Field f, int &lo, int &hi) {
  lo = 0, hi = 127;
  switch (f) {
    case F_BPM: lo = 40, hi = 240; break;
    case F_CH: lo = 1, hi = 16; break;
    case F_LEN: lo = 1, hi = kSteps; break;
    case F_RATE: hi = 3; break;
    case F_SWING: lo = 50, hi = 75; break;
    case F_SVEL: lo = 1; break;
    case F_SGATE: lo = 1, hi = 96; break;
    case F_SCHANCE: hi = 7; break;
    case F_SREP: lo = 1, hi = 4; break;
    case F_EHITS: hi = part().length; break;
    case F_EROT: hi = max(1, part().length - 1); break;
    case F_CC: lo = 1, hi = 119; break;
    case F_GRATE: hi = groove::kRates - 1; break;
    case F_GOCT: lo = 1, hi = 4; break;
    case F_GGATE: lo = 1, hi = groove::kGateSteps; break;
    default: break;
  }
}

// A rhythm as one bar per slot: taller and brighter for accents, joined up
// where a hit is held, and rising with the note in riffs.
void drawRhythm(uint8_t id, int x, int y, int w, int h, RGB c, RGB dim, int pos) {
  Groove g{};
  g.rhythm = id;
  const int n = groove::slotCount(g), cell = w / n;
  x += (w - n * cell) / 2;
  bool riff = false;
  for (int k = 0; k < n; ++k) riff |= groove::slotAt(g, k).kind == groove::Slot::One;
  for (int k = 0; k < n; ++k) {
    const groove::Slot s = groove::slotAt(g, k);
    const int sx = x + k * cell, gap = cell > 10 ? 4 : 2;
    if (s.kind == groove::Slot::Rest) {
      if (groove::slotAt(g, k, true).kind == groove::Slot::Rest) gfx::fill(sx, y + h - 3, cell - gap, 2, 1, dim, k == pos ? 255 : 90);
      continue;
    }
    const int bw = (s.ties + 1) * cell - gap;
    if (riff && s.kind == groove::Slot::One) {
      const int bh = max(4, h / 6), by = y + (h - bh) * (7 - s.index) / 7;
      gfx::fill(sx, by, bw, bh, 2, c, s.accent ? 255 : 170);
    } else {
      const int bh = s.accent > 0 ? h : (s.accent < 0 ? h * 2 / 5 : h * 7 / 10);
      gfx::fill(sx, y + h - bh, bw, bh, 2, c, s.accent > 0 ? 255 : 170);
    }
  }
  if (pos >= 0 && pos < n) gfx::fill(x + pos * cell, y + h + 3, cell - (cell > 10 ? 4 : 2), 3, 1, kHi);
}

int8_t arpPos() { return seq::currentPattern() == s_pat ? seq::grooveSlot(s_sel) : -1; }

void drawArp() {
  const Groove &g = arp();
  char buf[40];
  if (cfg().type == TrackType::Drum) {
    gfx::textCentered(240, 160, "arps and rhythms play lead and chord tracks", gfx::kWhite, kFontMid, 8);
    gfx::textCentered(240, 186, "this one is a drum track", gfx::kGrey, kFontMid, 8);
    return;
  }
  const groove::Rhythm *r = groove::rhythm(g.rhythm);
  for (int d = 0; d < 2; ++d) {
    const Rect &k = d ? kArpNext : kArpPrev;
    gfx::glass(k.x, k.y, k.w, k.h, 14);
    gfx::iconCentered(d ? kIcon_right : kIcon_left, k.cx(), k.cy(), gfx::kWhite);
  }
  gfx::glass(kArpBox.x, kArpBox.y, kArpBox.w, kArpBox.h, 14, 34);
  if (r) {
    gfx::text(kArpBox.x + 12, kArpBox.y + 20, r->name, gfx::kWhite, kFontMid);
    const char *group = groove::groupName((g.rhythm - 1) / 16);
    gfx::text(kArpBox.x + kArpBox.w - 12 - int(strlen(group)) * 6, kArpBox.y + 19, group, gfx::kGrey, kFontSmall);
    drawRhythm(g.rhythm, kArpBox.x + 12, kArpBox.y + 27, 320, 24, trackColor(), gfx::kGrey, arpPos());
  } else {
    gfx::textCentered(kArpBox.cx(), kArpBox.y + 28, "no rhythm", gfx::kWhite, kFontMid, 8);
    gfx::textCentered(kArpBox.cx(), kArpBox.y + 46, arpOn() ? "a steady run at this speed" : "tap to choose one",
                      gfx::kGrey, kFontSmall, 6);
  }
  // A riff names its own notes, so the order has nothing to decide.
  const bool riff = r && !strpbrk(r->slots, "xXo");
  for (int i = 0; i < groove::kOrders; ++i) {
    const Rect q = orderRect(i);
    const bool on = i == g.order % groove::kOrders && !riff;
    if (on) gfx::fill(q.x, q.y, q.w, q.h, 12, kHi, 235);
    else gfx::glass(q.x, q.y, q.w, q.h, 12, riff ? 10 : 22);
    gfx::textCentered(q.cx(), q.cy() + 5, i == groove::Chord && cfg().type == TrackType::Lead ? "note" : groove::orderName(i),
                      on ? gfx::kInk : (riff ? gfx::kGrey : gfx::kWhite), kFontMid, 8);
  }
  drawDial(arpKnobCx(0), kArpKnobCy, kArpKnobR, kArpKnobs[0], groove::rateIndex(g), 0, groove::kRates - 1,
           groove::rateName(groove::rateIndex(g)), false);
  snprintf(buf, sizeof(buf), "%d", groove::octaves(g));
  drawDial(arpKnobCx(1), kArpKnobCy, kArpKnobR, kArpKnobs[1], groove::octaves(g), 1, 4, buf, false);
  snprintf(buf, sizeof(buf), "%d%%", groove::gateIndex(g) * 5);
  drawDial(arpKnobCx(2), kArpKnobCy, kArpKnobR, kArpKnobs[2], groove::gateIndex(g), 1, groove::kGateSteps, buf, false);
  const bool hold = !(g.flags & kGrooveNoHold), again = g.flags & kGrooveRestart;
  drawBigKey(arpKeyRect(0), kIcon_loop, "hold", hold, kHi);
  drawBigKey(arpKeyRect(1), kIcon_restart, "restart", again, kHi);
}

void drawLibrary() {
  for (int i = 0; i < groove::kGroups; ++i) {
    const Rect r = groupRect(i);
    const bool on = i == s_group;
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 12, gfx::kWhite, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 12);
    gfx::textCentered(r.cx(), r.cy() + 5, groove::groupName(i), on ? gfx::kInk : gfx::kWhite, kFontSmall, 6);
  }
  for (int i = 0; i < groove::kPerGroup; ++i) {
    const Rect r = rhythmRect(i);
    const uint8_t id = groove::rhythmId(s_group, i);
    const bool on = arp().rhythm == id;
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 12, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 12);
    gfx::textCentered(r.cx(), r.y + 17, groove::rhythm(id)->name, on ? gfx::kInk : gfx::kWhite, kFontSmall, 6);
    drawRhythm(id, r.x + 7, r.y + 24, 97, 16, on ? gfx::kInk : trackColor(), on ? gfx::kInk : gfx::kGrey, -1);
  }
  const bool none = !arp().rhythm;
  if (none) gfx::fill(kRhythmOff.x, kRhythmOff.y, kRhythmOff.w, kRhythmOff.h, 12, kHi, 235);
  else gfx::glass(kRhythmOff.x, kRhythmOff.y, kRhythmOff.w, kRhythmOff.h, 12);
  gfx::textCentered(kRhythmOff.cx(), kRhythmOff.cy() + 5, "none", none ? gfx::kInk : gfx::kWhite, kFontMid, 8);
  gfx::textCentered(240, kRhythmOff.cy() + 5, seq::playing() ? "changes as you tap" : "press play to hear them", gfx::kGrey,
                    kFontSmall, 6);
  gfx::fill(kRhythmDone.x, kRhythmDone.y, kRhythmDone.w, kRhythmDone.h, 12, gfx::kWhite, 235);
  gfx::textCentered(kRhythmDone.cx(), kRhythmDone.cy() + 5, "done", gfx::kInk, kFontMid, 8);
}

void drawAutoSetup() {
  const int lane = editLane(), cc = laneCc(*P, s_sel, lane);
  char buf[12];
  for (int i = 0; i < 8; ++i) {
    const Rect r = cell4(i);
    const bool on = kCcPresets[i] == cc;
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    gfx::textCentered(r.cx(), r.y + 28, ccName(kCcPresets[i]), on ? gfx::kInk : gfx::kWhite, kFontMid, 8);
    snprintf(buf, sizeof(buf), "cc %d", kCcPresets[i]);
    gfx::textCentered(r.cx(), r.y + 46, buf, on ? gfx::kInk : gfx::kGrey, kFontSmall, 6);
  }
  const bool smooth = laneSmooth(*P, s_sel, lane);
  const bool sure = armed(millis()) && s_armedAct == kArmLane;
  snprintf(buf, sizeof(buf), "cc %d", cc);
  drawBigKey(autoKeyRect(AK_CC), kIcon_channel, buf, false, gfx::kWhite);
  drawBigKey(autoKeyRect(AK_SMOOTH), smooth ? kIcon_swing : kIcon_steps, smooth ? "smooth" : "stepped", false,
             gfx::kWhite);
  drawBigKey(autoKeyRect(AK_CLEAR), kIcon_clear, sure ? "sure?" : "clear", sure, kRed);
  drawBigKey(autoKeyRect(AK_DONE), kIcon_velocity, "done", true, gfx::kWhite);
}

void drawValue() {
  const Field f = s_valField;
  const KnobDef k = valueDef(f);
  const int v = getValue(f);
  char buf[16];
  bool plain = false;  // digits only: use the tall numerals
  switch (f) {
    case F_PGM: plain = v >= 0; snprintf(buf, sizeof(buf), v < 0 ? "off" : "%d", v + 1); break;
    case F_NOTE: case F_SNOTE: noteName(uint8_t(v), buf, sizeof(buf)); break;
    case F_RATE: snprintf(buf, sizeof(buf), "%s", rateName(v)); break;
    case F_SWING: snprintf(buf, sizeof(buf), "%d%%", v); break;
    case F_SGATE: snprintf(buf, sizeof(buf), "%d%%", v * 100 / kTicksPer16th); break;
    case F_SCHANCE: snprintf(buf, sizeof(buf), "%d%%", chancePercent(7 - v)); break;
    case F_SREP: snprintf(buf, sizeof(buf), "%dx", v); break;
    case F_GRATE: snprintf(buf, sizeof(buf), "%s", groove::rateName(v)); break;
    case F_GGATE: snprintf(buf, sizeof(buf), "%d%%", v * 5); break;
    default: plain = true; snprintf(buf, sizeof(buf), "%d", v); break;
  }
  const bool dragging = s_press.active && s_press.target == T_FIELD && s_press.dragged;
  gfx::glass(kValBox.x, kValBox.y, kValBox.w, kValBox.h, 16, dragging ? 50 : 22);
  gfx::textCentered(kValBox.cx(), kValBox.y + 22, f == F_BPM ? "tempo, bpm" : k.name, gfx::kGrey, kFontMid, 8);
  gfx::textBoxCentered(kValBox.cx(), kValBox.y + 62, buf, gfx::kWhite, plain ? kFontValue : kFontValueText, false);
  int lo, hi;
  valueRange(f, lo, hi);
  const int w = kValBox.w - 32;
  gfx::fill(kValBox.x + 16, kValBox.y + 102, w, 4, 2, gfx::kWhite, 40);
  const int lit = w * constrain(v - lo, 0, hi - lo) / max(1, hi - lo);
  if (lit > 0) gfx::fill(kValBox.x + 16, kValBox.y + 102, lit, 4, 2, k.color, 255);

  const bool held = s_press.active && s_press.target == T_NUDGE;
  auto key = [&](const Rect &r, int step) {
    const bool on = held && s_press.index == step;
    if (on) gfx::fill(r.x, r.y, r.w, r.h, 16, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 16);
    snprintf(buf, sizeof(buf), "%+d", step);
    gfx::textBoxCentered(r.cx(), r.cy(), buf, on ? gfx::kInk : gfx::kWhite, kFontValueText, false);
  };
  key(kValMinus, -1);
  key(kValPlus, 1);
  const int big = bigStep(f), n = big ? 4 : 2, mid = big ? 1 : 0;
  if (big) {
    key(valKeyRect(0, n), -big);
    key(valKeyRect(3, n), big);
  }
  if (f == F_BPM) drawBigKey(valKeyRect(mid, n), kIcon_add, "tap", false, gfx::kWhite);
  else drawBigKey(valKeyRect(mid, n), kIcon_undo, "reset", false, gfx::kWhite, v != s_valStart);
  drawBigKey(valKeyRect(mid + 1, n), kIcon_steps, "done", true, gfx::kWhite);
}

// Centre of a wheel item: 12 o'clock first, then clockwise.
// `open` runs from 0 (all at the hub) to 1; the ring turns as it opens.
void wheelPos(int i, float open, int &x, int &y) {
  const float a = i * (6.2831853f / kMenuItems) - (1.f - open) * 1.2f;
  x = kWheelX + int(lroundf(kWheelR * open * sinf(a)));
  y = kWheelY - int(lroundf(kWheelR * open * cosf(a)));
}

// What the finger is on: an item, or the hub (kMenuClose).
int menuAt(int x, int y) {
  const int dx = x - kWheelX, dy = y - kWheelY;
  if (dx * dx + dy * dy < kWheelHub * kWheelHub) return kMenuClose;
  const float turn = atan2f(float(dx), float(-dy)) / 6.2831853f;  // -0.5 .. 0.5, 0 = up
  return (int(lroundf(turn * kMenuItems)) + kMenuItems) % kMenuItems;
}

void drawMenu() {
  const int hot = s_press.active && s_press.target == T_MENU ? s_press.index : kMenuNone;
  const int here = menuFor(s_menuFrom);
  const float t = progress(s_wheelAt, kWheelMs), open = easeBack(t);
  const float swell = easeOut(progress(s_hotAt, 120));
  for (int n = 0; n <= kMenuItems; ++n) {  // the highlighted item last, on top of its neighbours
    const int i = n < kMenuItems ? n : hot;
    if (i < 0 || (n < kMenuItems && i == hot)) continue;
    int x, y;
    wheelPos(i, open, x, y);
    const bool on = i == hot, dim = i == M_UNDO && !canUndo();
    const int size = int(kWheelItem * (0.35f + 0.65f * fminf(open, 1.f))) + (on ? int(14 * swell) : 0);
    const int h = size / 2;
    y = constrain(y, h, board::SCREEN_H - h);
    if (on) gfx::fill(x - h, y - h, size, size, h + 1, kHi, 255);
    else gfx::glass(x - h, y - h, size, size, h + 1, i == here ? 70 : 30);
    if (t < 0.4f) continue;  // too small to read yet
    const RGB fg = on ? gfx::kInk : (dim ? gfx::kGrey : gfx::kWhite);
    gfx::iconCentered(*kMenuTable[i].icon, x, y - 7, i == here && !on ? kHi : fg, dim ? 90 : 255);
    gfx::textCentered(x, y + 18, kMenuTable[i].name, fg, kFontTiny, 5);
  }
  // Hub: what letting go will do, readable past the finger.
  const bool closing = hot == kMenuClose;
  if (closing) gfx::fill(kWheelX - 60, kWheelY - 60, 120, 120, 60, gfx::kWhite, 235);
  else gfx::glass(kWheelX - 60, kWheelY - 60, 120, 120, 60, 22);
  if (hot >= 0) {
    gfx::iconCentered(*kMenuTable[hot].icon, kWheelX, kWheelY - 14, kHi);
    gfx::textCentered(kWheelX, kWheelY + 22, kMenuTable[hot].name, gfx::kWhite, kFontLarge, 12);
  } else {
    gfx::textCentered(kWheelX, kWheelY + 8, "close", closing ? gfx::kInk : gfx::kGrey, kFontLarge, 12);
  }
}

void drawInfo() {
  gfx::glass(kDialog.x, kDialog.y, kDialog.w, kDialog.h, 20, 34, 60, 140);
  gfx::iconCentered(kIcon_info, kDialog.x + 28, kDialog.y + 30, gfx::kWhite);
  char line[48];
  snprintf(line, sizeof(line), "Glasshopper %s", kVersion);
  gfx::text(kDialog.x + 48, kDialog.y + 35, line, gfx::kWhite, kFontMid);
  gfx::text(kDialog.x + 20, kDialog.y + 60, "Made by FintonLabs", gfx::kWhite, kFontMid);
  gfx::text(kDialog.x + 20, kDialog.y + 77, "fintonlabs.com", gfx::kGrey, kFontSmall);
  gfx::text(kDialog.x + 20, kDialog.y + 93, "Icons: Solar by 480 Design, CC BY 4.0", gfx::kGrey, kFontSmall);
  const MidiOut::Stats st = M->stats();
  snprintf(line, sizeof(line), "USB %s  sent %lu  dropped %lu", M->connected() ? "on" : "off",
           (unsigned long)st.sent, (unsigned long)st.dropped);
  gfx::text(kDialog.x + 20, kDialog.y + 109, line, gfx::kGrey, kFontSmall);

  // MIDI clock: follow incoming clock, and/or send ours.
  const struct { Rect r; bool on; const char *title; const char *value; } toggles[4] = {
      {kClockIn, bool(P->clockExt), "clock source", P->clockExt ? "external" : "internal"},
      {kClockOut, !P->clockExt && !P->clockOutOff, "send clock",
       P->clockExt ? "off (ext)" : (P->clockOutOff ? "off" : "on")},
      {kTheme, false, "theme", P->theme == 2 ? "studio" : (P->theme == 1 ? "flat" : "glass")},
      {kMotion, !P->motionOff, "motion", P->motionOff ? "off" : "on"},
  };
  for (const auto &t : toggles) {
    if (t.on) gfx::fill(t.r.x, t.r.y, t.r.w, t.r.h, 14, kHi, 235);
    else gfx::glass(t.r.x, t.r.y, t.r.w, t.r.h, 14);
    gfx::text(t.r.x + 12, t.r.y + 26, t.title, t.on ? gfx::kInk : gfx::kGrey, kFontSmall);
    gfx::text(t.r.x + 12, t.r.y + 54, t.value, t.on ? gfx::kInk : gfx::kWhite, kFontMid);
  }
  if (P->clockExt) {
    const uint16_t ext = seq::externalBpm();
    if (ext) snprintf(line, sizeof(line), "receiving clock: %d bpm", ext);
    else snprintf(line, sizeof(line), "no clock coming in");
    gfx::text(kDialog.x + 20, kDialog.y + 210, line, ext ? kHi : gfx::kGrey, kFontSmall);
  }

  gfx::fill(kDialogClose.x, kDialogClose.y, kDialogClose.w, kDialogClose.h, 14, gfx::kWhite, 235);
  gfx::textCentered(kDialogClose.cx(), kDialogClose.cy() + 5, "close", gfx::kInk, kFontMid, 8);
  const bool bt = ble::state() == ble::State::Connected;
  if (bt) gfx::fill(kDialogBle.x, kDialogBle.y, kDialogBle.w, kDialogBle.h, 14, kHi, 235);
  else gfx::glass(kDialogBle.x, kDialogBle.y, kDialogBle.w, kDialogBle.h, 14);
  gfx::textCentered(kDialogBle.cx(), kDialogBle.cy() + 5, "bluetooth", bt ? gfx::kInk : gfx::kWhite, kFontMid, 8);
  gfx::glass(kDialogUpdate.x, kDialogUpdate.y, kDialogUpdate.w, kDialogUpdate.h, 14);
  gfx::icon(kIcon_upload, kDialogUpdate.x + 12, kDialogUpdate.cy() - 9, gfx::kGrey);
  gfx::text(kDialogUpdate.x + 38, kDialogUpdate.cy() + 5, "update", gfx::kWhite, kFontMid);
}

void drawBle() {
  const ble::State st = ble::state();
  const char *current = ble::currentName();
  const int n = ble::deviceCount();
  bool listed = false;
  for (int i = 0; i < ble::kMaxDevices; ++i) {
    const Rect r = bleRect(i);
    // The remembered instrument takes a row of its own when the search didn't see it.
    const bool extra = i == n && !listed && current[0];
    if (i >= n && !extra) {
      gfx::fill(r.x, r.y, r.w, r.h, 14, gfx::kWhite, 8);
      if (i == 0 && st != ble::State::Off) {
        gfx::text(r.x + 14, r.cy() + 5, st == ble::State::Scanning ? "searching..." : "nothing found yet",
                  gfx::kGrey, kFontMid);
      }
      continue;
    }
    const char *name = extra ? current : ble::deviceName(i);
    const bool mine = !strcmp(name, current);
    listed |= mine;
    const bool lit = mine && st == ble::State::Connected;
    if (lit) gfx::fill(r.x, r.y, r.w, r.h, 14, kHi, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14, 34);
    gfx::text(r.x + 14, r.y + 26, name, lit ? gfx::kInk : gfx::kWhite, kFontMid);
    const char *what = !mine ? "tap to connect"
                       : lit ? "connected, tap to forget"
                       : st == ble::State::Connecting ? "connecting..."
                       : st == ble::State::Off ? "remembered" : "not answering, tap to forget";
    gfx::text(r.x + 14, r.y + 46, what, lit ? gfx::kInk : gfx::kGrey, kFontSmall);
  }
  const bool on = ble::on();
  auto side = [](int i, const char *label, bool lit, RGB color, bool enabled) {
    const Rect r = sideRect(i);
    if (lit) gfx::fill(r.x, r.y, r.w, r.h, 14, color, 235);
    else gfx::glass(r.x, r.y, r.w, r.h, 14);
    gfx::textCentered(r.cx(), r.cy() + 5, label, lit ? gfx::kInk : (enabled ? gfx::kWhite : gfx::kGrey), kFontMid, 8);
  };
  side(0, on ? "radio on" : "radio off", on, kHi, true);
  side(1, st == ble::State::Scanning ? "searching" : "search", false, gfx::kWhite, on);
  side(3, "done", true, gfx::kWhite, true);
}

void blePress(const touch::Point &p) {
  s_dirty = true;
  if (sideRect(0).hit(p.x, p.y, 3)) {
    ble::setOn(!ble::on());
    if (ble::on()) ble::scan();
    return;
  }
  if (sideRect(1).hit(p.x, p.y, 3)) {
    if (ble::on()) ble::scan();
    return;
  }
  if (sideRect(3).hit(p.x, p.y, 3)) return openView(V_INFO);
  if (!ble::on()) return;
  const char *current = ble::currentName();
  const int n = ble::deviceCount();
  for (int i = 0; i < ble::kMaxDevices; ++i) {
    if (!bleRect(i).hit(p.x, p.y, 3)) continue;
    if (i < n && strcmp(ble::deviceName(i), current)) ble::connect(i);
    else if (current[0] && (i < n || i == n)) ble::forget();
  }
}

void render() {
  if (s_bgTrack != s_sel) {
    gfx::renderBackground(trackColor());
    s_bgTrack = s_sel;
  }
  const uint32_t t0 = micros();
  gfx::beginFrame(s_view == V_MENU ? gfx::scratch() : nullptr);
  const uint32_t t1 = micros();
  if (s_view == V_INFO) {
    drawInfo();
  } else if (s_view == V_MENU) {
    drawMenu();
  } else {
    drawTopBar();
    s_phase[1] = micros() - t1;
    switch (s_view) {
      case V_PADS: drawPads(); break;
      case V_NOTES: drawNotes(); break;
      case V_VEL: drawVelocity(); break;
      case V_TRACK: drawTrackPage(); break;
      case V_SONG: drawSong(); break;
      case V_KEY: drawKeyPicker(); break;
      case V_STEP: drawStepEditor(); break;
      case V_TOOLS: drawTools(); break;
      case V_FILES: drawFiles(); break;
      case V_TRACKS: drawTracks(); break;
      case V_NAME: drawName(); break;
      case V_BLE: drawBle(); break;
      case V_ARP: drawArp(); break;
      case V_RHYTHM: drawLibrary(); break;
      case V_VALUE: drawValue(); break;
      case V_AUTO: drawAutoSetup(); break;
      default: break;
    }
    if (usesPages(s_view)) drawPages();
  }
  if (s_toast[0] && millis() - s_toastAt < kToastMs) {  // short confirmation of what just happened
    const int w = int(strlen(s_toast)) * 8 + 40;
    const uint32_t age = millis() - s_toastAt;
    float up = easeOut(progress(s_toastAt, kToastMoveMs));  // rises into place, then drops away
    if (motion() && s_freeze < 0 && age > kToastMs - kToastMoveMs) up = float(kToastMs - age) / kToastMoveMs;
    const int y = 320 - int(58 * up);
    gfx::fill(240 - w / 2, y, w, 44, 14, gfx::kInk, 235);
    gfx::fill(240 - w / 2, y, w, 44, 14, gfx::kWhite, 18);
    gfx::textCentered(240, y + 27, s_toast, gfx::kWhite, kFontMid, 8);
  }
  s_phase[0] = t1 - t0;
  s_phase[2] = micros() - t1;
}

// One frame of the running transition; the last one is the new page itself.
void stepTransition() {
  Transition &tr = s_trans;
  const float t = progress(tr.t0, tr.kind == Transition::Iris ? kIrisMs : kSlideMs);
  if (t >= 1.f) {
    tr.kind = Transition::None;
    display::flush(tr.to);
    display::release();
    return;
  }
  const float e = easeOut(t);
  if (tr.kind == Transition::Iris) {
    const int fx = max(tr.x, board::SCREEN_W - tr.x), fy = max(tr.y, board::SCREEN_H - tr.y);
    gfx::iris(tr.from, tr.to, tr.x, tr.y, 20 + e * (sqrtf(float(fx * fx + fy * fy)) - 16), kHi);
  } else {
    const int w = pageRect(0).x - 4;  // the page keys and the top bar stay put
    gfx::slide(tr.from, tr.to, tr.dir * int(e * w), w, kBodyY - 4);
  }
  display::flush();
}

void finishTransition() {
  if (s_trans.kind == Transition::None) return;
  s_trans.kind = Transition::None;
  display::release();
  s_dirty = true;
}

// Draw the current state. When the page, track or pattern differs from the
// last drawing, the new picture opens from the finger; another bar slides in.
void draw() {
  static View lastView = V_PADS;
  static int lastSel = -1, lastPat = 0, lastPage = 0;
  const uint32_t now = millis();
  Transition::Kind kind = Transition::None;
  if (motion() && lastSel >= 0 && display::shown()) {
    if (s_view == V_MENU) kind = Transition::None;  // the wheel brings its own movement
    else if (s_view != lastView || s_sel != lastSel) kind = Transition::Iris;
    else if (s_pat != lastPat) kind = now - s_lastTouch < 500 ? Transition::Iris : Transition::None;
    else if (s_page != lastPage && usesPages(s_view)) kind = Transition::Slide;
  }
  if (s_view == V_MENU && lastView != V_MENU) {
    if (lastView != s_menuFrom) {  // the page behind hasn't been drawn yet (the board was busy saving)
      s_view = s_menuFrom;
      render();
      s_view = V_MENU;
      gfx::dim(gfx::scratch(), display::target());
    } else {
      gfx::dim(gfx::scratch(), display::shown());
    }
    s_wheelAt = now;
  }
  const int dir = s_page > lastPage ? 1 : -1;
  lastView = s_view;
  lastSel = s_sel;
  lastPat = s_pat;
  lastPage = s_page;

  render();
  if (kind == Transition::None) {
    display::flush();
    return;
  }
  s_trans.kind = kind;
  s_trans.from = display::shown();
  s_trans.to = display::target();
  s_trans.x = s_finger.x;
  s_trans.y = s_finger.y;
  s_trans.dir = dir;
  display::hold(s_trans.from);
  display::hold(s_trans.to);
  s_trans.t0 = millis();
  stepTransition();
}

// Is something on screen still moving?
bool animating() {
  if (!motion()) return false;
  if (s_view == V_INFO) return s_toast[0] && progress(s_toastAt, kToastMoveMs) < 1.f;
  if (s_toast[0] && (progress(s_toastAt, kToastMoveMs) < 1.f || millis() - s_toastAt > kToastMs - kToastMoveMs)) return true;
  if (s_view == V_MENU) return progress(s_wheelAt, kWheelMs) < 1.f || progress(s_hotAt, 120) < 1.f;
  if (s_view == V_PADS && (progress(s_hitAt, kHitMs) < 1.f || progress(s_popAt, kPopMs) < 1.f)) return true;
  return seq::playing() && progress(s_beatAt, kBeatMs) < 1.f;
}

// ---- Touch ---------------------------------------------------------------------
void selectTrack(int i) {
  s_sel = constrain(i, 0, kTracks - 1);
  s_noteTop = int(cfg().note) + 4;
  clampNoteTop();
  s_page = constrain(s_page, 0, pageCount() - 1);
  seq::setRecordTrack(s_sel);
  s_dirty = true;
}

void selectPattern(int i) {
  s_pat = constrain(i, 0, kPatterns - 1);
  s_page = constrain(s_page, 0, pageCount() - 1);
  s_dirty = true;
}

void openView(View v) {
  s_armedAct = -1;
  if (v == V_FILES) {
    sdcard::refresh();
    s_status[0] = 0;
  }
  if (v == V_TRACKS && s_view != V_NAME) s_trackMode = TM_SELECT;
  s_view = v;
  s_armedAt = 0;
  s_dirty = true;
}

void openValue(Field f) {
  if (s_view != V_VALUE) s_valReturn = s_view;
  s_valField = f;
  s_valStart = getValue(f);
  s_tapCount = 0;
  s_armedAt = 0;
  s_view = V_VALUE;
  s_dirty = true;
}

void closeValue() {
  s_guardUntil = s_evT + kGuardMs;  // a bounce must not land on what is behind the panel
  openView(s_valReturn);
}

// Tap tempo: the average over the last few taps; a 2 s pause starts again.
void tapTempo(uint32_t now) {
  if (s_tapCount && now - s_taps[s_tapCount - 1] > 2000) s_tapCount = 0;
  if (s_tapCount == 8) {
    memmove(&s_taps[0], &s_taps[1], sizeof(uint32_t) * 7);
    s_tapCount = 7;
  }
  s_taps[s_tapCount++] = now;
  if (s_tapCount < 3) return;
  const uint32_t span = s_taps[s_tapCount - 1] - s_taps[0];
  if (span) setValue(F_BPM, int((60000UL * (s_tapCount - 1) + span / 2) / span));
}

void padTouched(int k, bool first) {
  TrackSeq &t = part();
  const TrackConfig &c = cfg();
  const int i = s_page * kPageSteps + k;
  if (k < 0 || i >= t.length || i == s_press.last) return;
  Step &s = t.steps[i];
  if (first) s_press.paintOn = !stepOn(s);  // the first pad decides: paint on or off
  if (stepOn(s) != s_press.paintOn) {
    keep();
    setStepOn(s, s_press.paintOn);
    if (s.vel == 0) s.vel = 100;
    if (s.gate == 0) s.gate = defaultGate(c.type);
    if (s.note == 0) s.note = c.note;
    s_popStep = i;
    s_popAt = millis();
    previewStep(i);  // every pad turned on sounds, playing or not
    changed();
  }
  s_press.last = i;
}

void gridTouched(int x, int y, bool first) {
  TrackSeq &t = part();
  const TrackConfig &c = cfg();
  const int k = (x - kGridX) / kColW;
  int row = (y - kGridY) / kRowH;
  if (cfg().type == TrackType::Chord) {  // a stroke stays on its row, so a wobble doesn't stack notes
    if (first) s_press.index = row;
    row = s_press.index;
  }
  if (x < kGridX || k < 0 || k >= kPageSteps || row < 0 || row >= kRows) return;
  const int i = s_page * kPageSteps + k;
  if (i >= t.length) return;
  int rows[kRows];
  gridRows(rows);
  if (rows[row] < 0) return;
  const uint8_t n = uint8_t(rows[row]);
  const int key = i * 128 + n;
  if (key == s_press.last) return;
  Step &s = t.steps[i];
  const bool there = hasNote(*P, s_pat, s_sel, i, n);
  if (first) s_press.paintOn = !there;  // tapping a lit note removes it
  if (s_press.paintOn && !there) {
    keep();
    addNote(*P, s_pat, s_sel, i, n);
    if (s.vel == 0) s.vel = 100;
    if (s.gate == 0) s.gate = defaultGate(c.type);
    if (c.type == TrackType::Chord) previewStep(i);
    else seq::preview(c.channel, n, s.vel);
    changed();
  } else if (!s_press.paintOn && there) {
    keep();
    removeNote(*P, s_pat, s_sel, i, n);
    changed();
  }
  s_press.last = key;
}

// Draw velocities or automation. A fast stroke skips columns, so the ones
// between two readings are filled in along the line. On an automation lane,
// dragging below zero removes points.
void velTouched(int x, int y) {
  if (x < velRect(0).x - 2 || x >= velRect(kPageSteps - 1).x + 24) return;
  TrackSeq &t = part();
  const int col = constrain((x - 6) / 26, 0, kPageSteps - 1);
  const int value = constrain((kVelBottom - y) * 127 / (kVelBottom - kVelTop), 0, 127);
  const bool erase = s_lane && y > kVelBottom + 8;
  const int from = s_press.last < 0 ? col : s_press.last, n = abs(col - from);
  const int v0 = s_press.last < 0 ? value : s_press.startValue;
  for (int d = n ? 1 : 0; d <= n; ++d) {
    const int i = s_page * kPageSteps + from + (col > from ? d : -d);
    if (i >= t.length) continue;
    const int v = n ? v0 + (value - v0) * d / n : value;
    uint8_t &cell = s_lane ? autoLane(s_lane - 1)[i] : t.steps[i].vel;
    const uint8_t next = s_lane ? (erase ? 0 : uint8_t(v + 1)) : uint8_t(max(1, v));
    if (cell == next) continue;
    keep();
    cell = next;
    changed();
    if (s_lane && !erase && i % kPageSteps == col) {  // heard at once, which also lets a DAW learn the control
      seq::sendControl(cfg().channel, laneCc(*P, s_sel, s_lane - 1), uint8_t(v));
    }
  }
  s_press.last = col;
  s_press.startValue = value;
}

void velPress(const touch::Point &p) {
  if (p.y >= kVelY - 3) {
    s_press.target = T_VEL;
    velTouched(p.x, p.y);
    return;
  }
  for (int i = 0; i < 4; ++i) {
    if (!laneRect(i).hit(p.x, p.y, 3)) continue;
    if (i < 3) s_lane = i;
    else if (s_lane) openView(V_AUTO);
    else toast("pick a lane first");
    s_dirty = true;
  }
}

void openTools() {
  s_eucHits = 0;
  for (int i = 0; i < part().length; ++i) s_eucHits += stepOn(part().steps[i]);
  s_eucRot = 0;
  openView(V_TOOLS);
}

void menuChoose(int i) {
  const View back = pageBehind(s_menuFrom);
  switch (MenuId(i)) {
    case M_PADS: openView(V_PADS); break;
    case M_NOTES: openView(V_NOTES); break;
    case M_VEL: s_lane = 0; openView(V_VEL); break;
    case M_AUTO: s_lane = max(1, s_lane); openView(V_VEL); break;
    case M_TRACK: openView(V_TRACK); break;
    case M_TOOLS: openTools(); break;
    case M_ARP: openView(V_ARP); break;
    case M_TRACKS: s_returnView = back; openView(V_TRACKS); break;
    case M_SONG: openView(V_SONG); break;
    case M_FILES: openView(V_FILES); break;
    case M_SETUP: s_returnView = back; openView(V_INFO); break;
    case M_UNDO:
      openView(s_menuFrom);
      if (!canUndo()) toast("nothing to undo");
      else undo();
      break;
  }
}

void namePress(const touch::Point &p) {
  int n = strlen(s_name);
  auto type = [&](char c) {
    if (n >= kNameLen) return;
    s_name[n++] = c;
    s_name[n] = 0;
    s_nameUpper = c == ' ';  // capitals to start each word
  };
  s_dirty = true;
  if (kNameSpace.hit(p.x, p.y, 2)) return type(' ');
  if (kNameCase.hit(p.x, p.y, 2)) {
    s_nameUpper = !s_nameUpper;
    return;
  }
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; kNameRows[row][col]; ++col) {
      if (!nameKeyRect(row, col).hit(p.x, p.y, 1)) continue;
      const char c = kNameRows[row][col];
      if (c == '\b') {
        if (n) s_name[--n] = 0;
        if (!n) s_nameUpper = true;
      } else if (c == '\n') {
        while (n && s_name[n - 1] == ' ') s_name[--n] = 0;
        if (n) {  // an empty name keeps the old one
          memset(cfg().name, 0, sizeof(cfg().name));
          memcpy(cfg().name, s_name, n);
          changed();
        }
        openView(V_TRACKS);
      } else {
        type(nameChar(c));
      }
      return;
    }
  }
}

void autoPress(const touch::Point &p, uint32_t now) {
  uint8_t &b = P->autoCc[s_sel][editLane()];
  for (int i = 0; i < 8; ++i) {
    if (!cell4(i).hit(p.x, p.y, 3)) continue;
    b = uint8_t((b & 0x80) | kCcPresets[i]);
    changed();
    return;
  }
  for (int i = 0; i < 4; ++i) {
    if (!autoKeyRect(i).hit(p.x, p.y, 3)) continue;
    switch (AutoKey(i)) {
      case AK_CC: startField(F_CC); break;
      case AK_SMOOTH:
        b ^= 0x80;
        changed();
        break;
      case AK_CLEAR:
        if (armed(now) && s_armedAct == kArmLane) {
          snapshot();
          memset(autoLane(editLane()), 0, kSteps);
          toast("lane cleared");
          s_armedAt = 0;
          changed();
        } else {
          s_armedAt = now;
          s_armedSave = false;
          s_armedAct = kArmLane;
          s_dirty = true;
        }
        break;
      case AK_DONE: openView(V_VEL); break;
    }
    return;
  }
}

// Knob rows: the whole column above the keys belongs to its knob.
int knobColumn(int x, int n) { return constrain(x * n / 480, 0, n - 1); }

void startField(Field f) {
  s_press.target = T_FIELD;
  s_press.field = f;
  s_press.startValue = getValue(f);
  if (s_view != V_VALUE) s_snapPending = rebuildsSteps(f);
  s_dirty = true;
}

void openStepEditor(int i) {
  s_stepIdx = i;
  Step &s = editStep();
  if (!stepOn(s)) {
    keep();
    setStepOn(s, true);
    if (s.vel == 0) s.vel = 100;
    if (s.gate == 0) s.gate = defaultGate(cfg().type);
    changed();
  }
  if (s_view != V_STEP) s_returnView = s_view;
  s_view = V_STEP;
  s_dirty = true;
}

// Next empty pattern after `from`, or -1.
int nextEmptyPattern(int from) {
  for (int k = 1; k < kPatterns; ++k) {
    const int i = (from + k) % kPatterns;
    if (patternEmpty(*P, i)) return i;
  }
  return -1;
}

// Swap an entry with its pattern: the same step goes back and forward.
void swapHistory(HistoryEntry &h) {
  static PatternCopy cur;  // static: too big for the stack
  grab(cur, h.pattern);
  put(h.copy, h.pattern);
  memcpy(&h.copy, &cur, sizeof(cur));
  selectPattern(h.pattern);
  changed();
}

void undo() {
  if (!canUndo()) return toast("nothing to undo");
  swapHistory(s_hist[--s_histPos]);
  if (s_histPos) toast("undo, %d more", s_histPos);
  else toast("undo, that's all");
}

void redo() {
  if (s_histPos == s_histEnd) return toast("nothing to redo");
  swapHistory(s_hist[s_histPos++]);
  toast("redo");
}

// An undo key: tap to undo, hold to redo.
void pressUndo() { s_press.target = T_UNDO; }

void stepPress(const touch::Point &p) {
  if (p.y < kKnobTop) return;
  if (p.y < kStepStripY - 6) {
    const int k = knobColumn(p.x, 5);
    if (k == 0 && cfg().type == TrackType::Drum) return;  // drum notes follow the track's sound
    startField(kStepKnobs[k].field);
    return;
  }
  const int len = part().length;
  if (kStepPrev.hit(p.x, p.y, 4) && s_stepIdx > 0) s_stepIdx--;
  else if (kStepNext.hit(p.x, p.y, 4) && s_stepIdx < len - 1) s_stepIdx++;
  else if (kStepToggle.hit(p.x, p.y, 4)) {
    keep();
    setStepOn(editStep(), !stepOn(editStep()));
    changed();
  } else if (kStepDone.hit(p.x, p.y, 4)) {
    openView(s_returnView);
    return;
  } else {
    return;
  }
  s_page = s_stepIdx / kPageSteps;
  previewStep(s_stepIdx);
  s_dirty = true;
}

void toolsPress(const touch::Point &p) {
  TrackSeq &q = part();
  const int len = q.length;
  if (p.y >= 136 && p.y < 240 && p.x < 254) {
    const int k = constrain((p.x - 2) / 84, 0, 2);
    const Field f[3] = {F_LEN, F_EHITS, F_EROT};
    startField(f[k]);
    return;
  }
  if (kToolRandom.hit(p.x, p.y, 3)) {
    snapshot();
    const TrackConfig &t = cfg();
    for (int i = 0; i < len; ++i) {
      Step &s = q.steps[i];
      const int odds = t.type == TrackType::Drum ? (i % 4 == 0 ? 60 : 25) : 40;
      const bool on = int(esp_random() % 100) < odds;
      setStepOn(s, on);
      if (!on) continue;
      s.vel = uint8_t(70 + esp_random() % 50);
      if (s.gate == 0) s.gate = defaultGate(t.type);
      if (t.type == TrackType::Drum) {
        s.note = t.note;
      } else {  // a note within an octave of the root, in the key when one is set
        int n = t.note + int(esp_random() % 13);
        if (P->scale) n = snapToKey(n, -1);
        s.note = uint8_t(constrain(n, 0, 127));
        memset(P->chords[s_pat].v[s_sel][i], 0, kVoices - 1);
        if (t.type == TrackType::Chord) {  // a triad in the key, or root, fifth and octave without one
          const int a = P->scale ? stepInKey(s.note, 2) : s.note + 7, b = P->scale ? stepInKey(s.note, 4) : s.note + 12;
          if (a <= 126) addNote(*P, s_pat, s_sel, i, uint8_t(a));
          if (b <= 126) addNote(*P, s_pat, s_sel, i, uint8_t(b));
        }
      }
    }
    toast("random");
    changed();
    return;
  }
  if (kToolDouble.hit(p.x, p.y, 3)) {
    if (len * 2 > kSteps) {
      toast("already %d steps", len);
      return;
    }
    snapshot();
    memcpy(&q.steps[len], &q.steps[0], sizeof(Step) * len);
    for (int l = 0; l < kLanes; ++l) memcpy(autoLane(l) + len, autoLane(l), len);
    auto &chords = P->chords[s_pat].v[s_sel];
    memcpy(&chords[len], &chords[0], sizeof(chords[0]) * len);
    q.length = len * 2;
    toast("doubled to %d steps", q.length);
    changed();
    return;
  }
  for (int i = 0; i < 4; ++i) {
    if (!toolKeyRect(i).hit(p.x, p.y, 3)) continue;
    switch (ToolKey(i)) {
      case TK_LEFT:
      case TK_RIGHT: {
        snapshot();
        Step tmp[kSteps];
        for (int k = 0; k < len; ++k) tmp[(k + (i == TK_RIGHT ? 1 : len - 1)) % len] = q.steps[k];
        memcpy(q.steps, tmp, sizeof(Step) * len);
        for (int l = 0; l < kLanes; ++l) {  // automation moves with its steps
          uint8_t av[kSteps];
          for (int k = 0; k < len; ++k) av[(k + (i == TK_RIGHT ? 1 : len - 1)) % len] = autoLane(l)[k];
          memcpy(autoLane(l), av, len);
        }
        auto &chords = P->chords[s_pat].v[s_sel];
        uint8_t cv[kSteps][kVoices - 1];
        for (int k = 0; k < len; ++k) memcpy(cv[(k + (i == TK_RIGHT ? 1 : len - 1)) % len], chords[k], kVoices - 1);
        memcpy(chords, cv, size_t(len) * (kVoices - 1));
        changed();
        break;
      }
      case TK_UNDO: pressUndo(); break;
      case TK_DONE: openView(V_TRACK); break;
    }
  }
}

void arpPress(const touch::Point &p) {
  if (cfg().type == TrackType::Drum) return;
  Groove &g = arp();
  if (kArpPrev.hit(p.x, p.y, 3) || kArpNext.hit(p.x, p.y, 3)) {
    keep();
    groove::pickRhythm(g, groove::stepRhythm(g.rhythm, p.x < 240 ? -1 : 1));
    changed();
  } else if (kArpBox.hit(p.x, p.y, 3)) {
    if (g.rhythm) s_group = (g.rhythm - 1) / 16;
    openView(V_RHYTHM);
  } else if (p.y >= kArpKnobTop - 2 && p.x < 256) {
    startField(kArpKnobs[constrain((p.x - 2) / 84, 0, 2)].field);
  } else if (arpKeyRect(0).hit(p.x, p.y, 3) || arpKeyRect(1).hit(p.x, p.y, 3)) {
    const bool hold = p.x < 369;
    keep();
    g.flags ^= hold ? kGrooveNoHold : kGrooveRestart;
    if (hold) toast(g.flags & kGrooveNoHold ? "plays for each step's length" : "holds until the next step");
    else toast(g.flags & kGrooveRestart ? "each step restarts it" : "rhythm runs with the bar");
    changed();
  } else {
    for (int i = 0; i < groove::kOrders; ++i) {
      if (!orderRect(i).hit(p.x, p.y, 2)) continue;
      const groove::Rhythm *r = groove::rhythm(g.rhythm);
      if (r && !strpbrk(r->slots, "xXo")) {
        toast("this riff sets its own order");
        return;
      }
      keep();
      g.order = uint8_t(i);
      changed();
      return;
    }
  }
}

void libraryPress(const touch::Point &p) {
  for (int i = 0; i < groove::kGroups; ++i) {
    if (!groupRect(i).hit(p.x, p.y, 2)) continue;
    s_group = i;
    s_dirty = true;
    return;
  }
  for (int i = 0; i < groove::kPerGroup; ++i) {
    if (!rhythmRect(i).hit(p.x, p.y, 2)) continue;
    keep();
    groove::pickRhythm(arp(), groove::rhythmId(s_group, i));
    changed();
    return;
  }
  if (kRhythmOff.hit(p.x, p.y, 3)) {
    keep();
    arp().rhythm = 0;
    changed();
  } else if (kRhythmDone.hit(p.x, p.y, 3)) {
    openView(V_ARP);
  }
}

void valuePress(const touch::Point &p, uint32_t now) {
  const Field f = s_valField;
  auto nudge = [&](int step) {
    s_press.target = T_NUDGE;
    s_press.field = f;
    s_press.index = step;
    s_press.startValue = getValue(f);
    setValue(f, getValue(f) + step);
    s_dirty = true;
  };
  if (kValMinus.hit(p.x, p.y, 3)) return nudge(-1);
  if (kValPlus.hit(p.x, p.y, 3)) return nudge(1);
  if (kValBox.hit(p.x, p.y)) return startField(f);
  const int big = bigStep(f), n = big ? 4 : 2, mid = big ? 1 : 0;
  if (big && valKeyRect(0, n).hit(p.x, p.y, 3)) return nudge(-big);
  if (big && valKeyRect(3, n).hit(p.x, p.y, 3)) return nudge(big);
  if (valKeyRect(mid + 1, n).hit(p.x, p.y, 3)) return closeValue();
  if (!valKeyRect(mid, n).hit(p.x, p.y, 3)) return;
  if (f == F_BPM) {
    tapTempo(now);
  } else if (rebuildsSteps(f)) {  // put the original steps back, not a fresh spread
    if (!s_snapPending) {
      undo();
      s_snapPending = true;
    }
    if (f == F_EHITS) s_eucHits = s_valStart;
    if (f == F_EROT) s_eucRot = s_valStart;
  } else {
    setValue(f, s_valStart);
  }
  s_dirty = true;
}

void songPress(const touch::Point &p, uint32_t now) {
  for (int i = 0; i < kPatterns; ++i) {
    if (!patRect(i).hit(p.x, p.y, 2)) continue;
    const bool again = i == s_pat;
    selectPattern(i);
    if (seq::playing() && !P->songMode) {
      // An empty pattern opens for editing but doesn't take over the sound, unless tapped again.
      if (patternEmpty(*P, i) && !again) toast("P%d is empty, tap again to play it", i + 1);
      else seq::queuePattern(i);  // switches at the end of the bar
    }
    s_armedAt = 0;
    return;
  }
  if (p.y >= kChainY - 4 && p.y < kChainY + kChainH + 6) {
    s_press.target = T_CHAIN;
    s_press.startValue = s_chainScroll;
    return;
  }
  for (int i = 0; i < kActs; ++i) {
    if (!actRect(i).hit(p.x, p.y, 3)) continue;
    switch (Act(i)) {
      case A_UNDO: pressUndo(); break;
      case A_MODE:
        P->songMode ^= 1;
        changed();
        break;
      case A_ADD:  // insert the selected pattern after the selected entry
        if (P->chainLen < kChainMax) {
          const int at = s_chainSel + 1;
          memmove(&P->chain[at + 1], &P->chain[at], P->chainLen - at);
          P->chain[at] = uint8_t(s_pat);
          P->chainLen++;
          toast("P%d added to song", s_pat + 1);
          s_chainSel = at;
          keepChainVisible(s_chainSel);
          changed();
        }
        break;
      case A_REMOVE:
        if (P->chainLen > 1) {
          memmove(&P->chain[s_chainSel], &P->chain[s_chainSel + 1], P->chainLen - s_chainSel - 1);
          P->chainLen--;
          s_chainSel = min(s_chainSel, P->chainLen - 1);
          keepChainVisible(s_chainSel);
          changed();
        }
        break;
      case A_DUP: {  // copy this pattern into the next empty one and edit that
        const int to = nextEmptyPattern(s_pat);
        if (to >= 0) {
          memcpy(&P->patterns[to], &P->patterns[s_pat], sizeof(PatternData));
          memcpy(&P->autos[to], &P->autos[s_pat], sizeof(PatternAuto));
          memcpy(&P->chords[to], &P->chords[s_pat], sizeof(PatternChords));
          toast("P%d copied to P%d", s_pat + 1, to + 1);
          selectPattern(to);
          changed();
        } else {
          toast("no empty pattern");
        }
        break;
      }
      case A_COPY:
        grab(s_clip, s_pat);
        s_hasClip = true;
        toast("copied P%d", s_pat + 1);
        break;
      case A_PASTE:
        if (!s_hasClip) break;
        if (patternEmpty(*P, s_pat) || (armed(now) && s_armedAct == A_PASTE)) {
          snapshot();
          put(s_clip, s_pat);
          toast("pasted into P%d", s_pat + 1);
          s_armedAt = 0;
          changed();
        } else {
          s_armedAt = now;  // overwriting a pattern with notes needs a second tap
          s_armedSave = false;
          s_armedAct = A_PASTE;
          s_dirty = true;
        }
        break;
      case A_CLEAR:  // every track of this pattern; lengths and rates go back to one bar of 1/16
        if (patternEmpty(*P, s_pat)) break;
        if (armed(now) && s_armedAct == A_CLEAR) {
          snapshot();
          clearPattern(*P, s_pat);
          toast("P%d cleared", s_pat + 1);
          s_armedAt = 0;
          changed();
        } else {
          s_armedAt = now;
          s_armedSave = false;
          s_armedAct = A_CLEAR;
          s_dirty = true;
        }
        break;
    }
    return;
  }
}

void beginPress(const touch::Point &p) {
  s_press = Press{};
  s_press.active = true;
  s_press.x0 = p.x;
  s_press.y0 = p.y;
  s_press.t0 = s_evT;
  s_press.target = T_OTHER;
  const uint32_t now = s_evT;
  s_lastTouch = now;

  if (s_view == V_KEY && p.y >= kBodyY - 3) {
    for (int i = 0; i < 12; ++i) {
      if (rootRect(i).hit(p.x, p.y, 2)) {
        P->keyRoot = uint8_t(i);
        if (!P->scale) P->scale = 1;  // picking a root turns the key on (major)
        clampNoteTop();
        seq::preview(cfg().channel, uint8_t(48 + i), 100);
        changed();
      }
    }
    for (int i = 0; i < kScales; ++i) {
      if (scaleRect(i).hit(p.x, p.y, 2)) {
        P->scale = uint8_t(i);
        clampNoteTop();
        changed();
      }
    }
    if (kKeyDone.hit(p.x, p.y, 4)) openView(V_NOTES);
    return;
  }

  if (s_view == V_MENU) {
    s_press.target = T_MENU;
    s_press.dragged = true;
    s_press.index = menuAt(p.x, p.y);
    s_hotAt = millis();
    s_dirty = true;
    return;
  }

  if (s_view == V_INFO) {
    if (kClockIn.hit(p.x, p.y, 3)) {
      P->clockExt ^= 1;
      seq::stop();
      if (!P->clockExt) seq::setBpm(P->bpm);  // back on the internal timer
      changed();
      return;
    }
    if (kMotion.hit(p.x, p.y, 3)) {
      P->motionOff ^= 1;
      changed();
      return;
    }
    if (kTheme.hit(p.x, p.y, 3)) {
      P->theme = (P->theme + 1) % 3;  // glass -> flat -> studio
      applyTheme();
      changed();
      return;
    }
    if (kClockOut.hit(p.x, p.y, 3)) {
      if (!P->clockExt) P->clockOutOff ^= 1;
      changed();
      return;
    }
    if (kDialogBle.hit(p.x, p.y, 4)) {
      openView(V_BLE);
      return;
    }
    if (kDialogUpdate.hit(p.x, p.y, 4)) {
      gfx::beginFrame();
      gfx::glass(60, 120, 360, 80, 20);
      gfx::text(84, 158, "Update mode", gfx::kWhite, kFontMid);
      gfx::text(84, 180, "run: pio run -t upload", gfx::kGrey, kFontSmall);
      display::flush();
      seq::stop();
      delay(50);
      enterBootloader();
    } else if (kDialogClose.hit(p.x, p.y, 4) || !kDialog.hit(p.x, p.y)) {
      openView(s_returnView);
    }
    return;
  }

  // Top bar
  if (p.y < kBodyY - 3) {
    if (kPlay.hit(p.x, p.y, 4)) {
      if (seq::recording()) {  // first tap ends the take, playback goes on
        seq::record(false);
        toast("recording off");
      } else {
        s_press.target = T_PLAY;
        s_press.paintOn = seq::playing();  // playing: a tap stops it, on release
        if (!s_press.paintOn) seq::play(s_pat, s_chainSel);
      }
      s_dirty = true;
    } else if (kTempo.hit(p.x, p.y, 2)) {
      if (P->clockExt) {
        toast("tempo follows clock");
      } else if (s_view == V_VALUE && s_valField == F_BPM) {
        closeValue();
      } else {  // opens at once, so a finger that slides off finds nothing else to change
        openValue(F_BPM);
        startField(F_BPM);
      }
    } else if (kChip.hit(p.x, p.y, 2)) {
      if (s_view == V_TRACKS) openView(s_returnView);
      else {
        s_returnView = pageBehind(s_view);
        openView(V_TRACKS);
      }
    } else if (kMenu.hit(p.x, p.y, 4)) {
      s_menuFrom = s_view == V_VALUE ? s_valReturn : s_view;
      openView(V_MENU);
      s_press.target = T_MENU;  // keep the finger down and slide to pick in one move
    }
    return;
  }

  if (usesPages(s_view) && p.x >= pageRect(0).x - 4) {
    const int i = constrain((p.y - kBodyY) / 65, 0, 3);
    if (i < pageCount()) {
      s_page = i;
      s_dirty = true;
    }
    return;
  }

  switch (s_view) {
    case V_PADS:
      s_press.target = T_PADS;
      for (int k = 0; k < kPageSteps; ++k) {
        if (padRect(k).hit(p.x, p.y, 4)) {
          s_press.index = k;
          padTouched(k, true);
        }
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
      velPress(p);
      break;
    case V_AUTO:
      autoPress(p, now);
      break;
    case V_TRACK: {
      if (p.y < kKnobTop) break;
      if (p.y < keyRect(0).y - 4) {
        const int k = knobColumn(p.x, 6);
        startField(kTrackKnobs[k].field);
        break;
      }
      for (int k = 0; k < kKeyCount; ++k) {
        if (!keyRect(k).hit(p.x, p.y, 3)) continue;
        TrackConfig &t = cfg();
        switch (Key(k)) {
          case K_TYPE:
            t.type = TrackType((int(t.type) + 1) % 3);  // drum, lead, chord
            if (t.type == TrackType::Chord) toast("up to %d notes per step", kVoices);
            changed();
            break;
          case K_KEY: openView(V_KEY); break;
          case K_TOOLS:
            openTools();
            break;
          case K_SEND: sendProgramNow(); s_dirty = true; break;
          case K_MUTE: t.muted ^= 1; changed(); break;
          case K_CLEAR:
            if (armed(now) && !s_armedSave && s_armedAct < 0) {
              snapshot();
              for (Step &s : part().steps) setStepOn(s, false);
              memset(P->autos[s_pat].v[s_sel], 0, sizeof(P->autos[s_pat].v[s_sel]));
              arp() = Groove{};
              toast("track cleared");
              s_armedAt = 0;
              changed();
            } else {
              s_armedAt = now;
              s_armedSave = false;
              s_armedAct = -1;
              s_dirty = true;
            }
            break;
        }
      }
      break;
    }
    case V_SONG:
      songPress(p, now);
      break;
    case V_STEP:
      stepPress(p);
      break;
    case V_TOOLS:
      toolsPress(p);
      break;
    case V_VALUE:
      valuePress(p, now);
      break;
    case V_TRACKS:
      for (int i = 0; i < 4; ++i) {
        if (trackModeRect(i).hit(p.x, p.y, 2)) {
          if (i == TM_SOLO && s_trackMode == TM_SOLO) seq::setSolo(0);  // again: everyone back in
          s_trackMode = i;
          return;
        }
      }
      for (int i = 0; i < kTracks; ++i) {
        if (!trackRect(i).hit(p.x, p.y, 2)) continue;
        s_press.target = T_TRACKCELL;
        s_press.index = i;
        return;
      }
      break;
    case V_NAME:
      namePress(p);
      break;
    case V_BLE:
      blePress(p);
      break;
    case V_ARP:
      arpPress(p);
      break;
    case V_RHYTHM:
      libraryPress(p);
      break;
    case V_FILES:
      for (int i = 0; i < sdcard::kSlots; ++i) {
        if (slotRect(i).hit(p.x, p.y, 4)) {
          s_slot = i;
          s_armedAt = 0;
          s_dirty = true;
        }
      }
      if (sideRect(0).hit(p.x, p.y, 3)) {
        sdcard::refresh();
        snprintf(s_status, sizeof(s_status), "%s", sdcard::mounted() ? "card ready" : "insert a card");
        s_dirty = true;
      }
      if (sideRect(1).hit(p.x, p.y, 3) && sdcard::mounted()) {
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
      if (sideRect(2).hit(p.x, p.y, 3) && sdcard::mounted() && sdcard::slotUsed(s_slot)) {
        const bool ok = sdcard::load(s_slot, *P);
        if (ok) {
          seq::setBpm(P->bpm);
          seq::setSolo(0);
          applyTheme();
          s_histPos = s_histEnd = 0;  // the old project's history
          s_chainSel = min(s_chainSel, P->chainLen - 1);
          s_chainScroll = 0;
          selectTrack(s_sel);
          storage::markChanged();
        }
        snprintf(s_status, sizeof(s_status), ok ? "loaded %02d" : "load failed", s_slot + 1);
        s_dirty = true;
      }
      if (sideRect(3).hit(p.x, p.y, 3)) {
        s_returnView = V_FILES;
        openView(V_INFO);
      }
      break;
    default: break;
  }
}

void movePress(const touch::Point &p) {
  s_lastTouch = s_evT;
  switch (s_press.target) {
    case T_PADS: {
      for (int k = 0; k < kPageSteps; ++k) {
        if (padRect(k).hit(p.x, p.y) && k != s_press.index) {
          s_press.dragged = true;  // painting across pads: no step editor
          padTouched(k, false);
        }
      }
      const uint32_t held = s_evT - s_press.t0;
      if (!s_press.dragged && s_press.index >= 0) {
        if (held >= kHoldMs) {
          openStepEditor(s_page * kPageSteps + s_press.index);
          s_press.target = T_OTHER;
        } else if (held > 120) {
          s_dirty = true;  // animate the hold bar
        }
      }
      break;
    }
    case T_GRID: {
      gridTouched(p.x, p.y, false);
      if (abs(p.x - s_press.x0) > 10 || abs(p.y - s_press.y0) > 10) s_press.dragged = true;
      if (!s_press.dragged && s_evT - s_press.t0 >= kHoldMs) {  // hold a note to edit its step
        const int k = (s_press.x0 - kGridX) / kColW;
        const int i = s_page * kPageSteps + k;
        if (k >= 0 && k < kPageSteps && i < part().length && stepOn(part().steps[i])) {
          openStepEditor(i);
          s_press.target = T_OTHER;
        }
      }
      break;
    }
    case T_VEL: velTouched(p.x, p.y); break;
    case T_KEYS: {
      // Drag the keyboard: pulling down reveals higher notes.
      const int top = max(stepInKey(s_press.startValue, (p.y - s_press.y0) / kRowH), lowestTop());
      if (top != s_noteTop) {
        s_noteTop = top;
        s_press.dragged = true;
        s_dirty = true;
      }
      break;
    }
    case T_FIELD: {
      if (!s_press.dragged && abs((p.x - s_press.x0) - (p.y - s_press.y0)) > kDragStart) {
        s_press.dragged = true;  // count from here, so the value doesn't jump
        s_press.x0 = p.x;
        s_press.y0 = p.y;
      }
      const int delta = (p.x - s_press.x0) - (p.y - s_press.y0);
      if (s_press.dragged) setValue(s_press.field, s_press.startValue + delta / dragScale(s_press.field));
      break;
    }
    case T_MENU: {
      if (!s_press.dragged && abs(p.x - s_press.x0) + abs(p.y - s_press.y0) > 30) s_press.dragged = true;
      const int at = s_press.dragged ? menuAt(p.x, p.y) : kMenuNone;
      if (at != s_press.index) {
        s_press.index = at;
        s_hotAt = millis();
        s_dirty = true;
      }
      break;
    }
    case T_NUDGE: {  // hold to repeat, at a steady rate however long a redraw takes
      int steps = 0;
      while (s_evT - s_press.t0 > 400) {
        s_press.t0 += 80;
        steps++;
      }
      if (steps) setValue(s_press.field, getValue(s_press.field) + steps * s_press.index);
      break;
    }
    case T_CHAIN: {
      const int dx = p.x - s_press.x0;
      if (!s_press.dragged && abs(dx) > 12) s_press.dragged = true;
      if (s_press.dragged) {
        const int maxScroll = max(0, int(P->chainLen) - kChainVisible);
        const int sc = constrain(s_press.startValue - dx / 59, 0, maxScroll);
        if (sc != s_chainScroll) {
          s_chainScroll = sc;
          s_dirty = true;
        }
      }
      break;
    }
    case T_TRACKCELL:
      if (!s_press.longDone && s_evT - s_press.t0 > 600) {
        P->cfg[s_press.index].muted ^= 1;  // hold a track to mute it
        s_press.longDone = true;
        changed();
      }
      break;
    case T_UNDO:
      if (!s_press.longDone && s_evT - s_press.t0 > kHoldMs) {
        s_press.longDone = true;
        redo();
      }
      break;
    case T_PLAY:  // hold: record incoming notes
      if (!s_press.longDone && s_evT - s_press.t0 > kHoldMs) {
        s_press.longDone = true;
        snapshot();
        seq::setRecordTrack(s_sel);
        s_recordAt = millis();
        toast("recording MIDI in");
      }
      break;
    default: break;
  }
}

void endPress() {
  switch (s_press.target) {
    case T_FIELD:
      if (!s_press.dragged && s_view != V_VALUE) openValue(s_press.field);  // a tap never changes the value
      if (s_view == V_VALUE) s_guardUntil = s_evT + kGuardMs;
      [[fallthrough]];
    case T_NUDGE:
      if (s_press.field == F_PGM && getValue(F_PGM) != s_press.startValue && !seq::playing()) sendProgramNow();
      break;
    case T_UNDO:
      if (!s_press.longDone) undo();
      break;
    case T_PLAY:
      if (!s_press.longDone && s_press.paintOn) seq::stop();
      break;
    case T_MENU:  // a plain tap on the menu key leaves the wheel open
      if (s_press.index == kMenuClose) openView(s_menuFrom);
      else if (s_press.index >= 0) menuChoose(s_press.index);
      break;
    case T_KEYS:
      if (!s_press.dragged) {
        const int row = (s_press.y0 - kGridY) / kRowH;
        int rows[kRows];
        gridRows(rows);
        if (row >= 0 && row < kRows && rows[row] >= 0) seq::preview(cfg().channel, uint8_t(rows[row]), 100);
      }
      break;
    case T_CHAIN:
      if (!s_press.dragged) {  // tap: select the entry and edit its pattern
        const int e = s_chainScroll + (s_press.x0 - 6) / 59;
        if (e >= 0 && e < P->chainLen) {
          s_chainSel = e;
          selectPattern(P->chain[e]);
          s_armedAt = 0;
        }
      }
      break;
    case T_TRACKCELL:
      if (!s_press.longDone) {
        switch (TrackMode(s_trackMode)) {
          case TM_SELECT:
            selectTrack(s_press.index);
            openView(s_returnView);  // pick a track and go straight back to editing
            break;
          case TM_MUTE:
            P->cfg[s_press.index].muted ^= 1;
            changed();
            break;
          case TM_SOLO: seq::setSolo(seq::solo() ^ uint16_t(1u << s_press.index)); break;
          case TM_NAME:
            selectTrack(s_press.index);
            snprintf(s_name, sizeof(s_name), "%s", cfg().name);
            s_nameUpper = false;
            openView(V_NAME);
            break;
        }
      }
      break;
    default: break;
  }
  s_press.active = false;
  s_dirty = true;
}

// While playing, pages follow the playhead unless the screen was touched recently.
void followPlayhead(uint32_t now) {
  if (!seq::playing() || s_press.active || now - s_lastTouch < kFollowDelayMs) return;
  if (P->songMode && !(s_view == V_VALUE && s_valField != F_BPM)) {  // the editor follows the song
    const int e = seq::chainPosition();
    if (e != s_chainSel && e < P->chainLen) {
      s_chainSel = e;
      keepChainVisible(e);
      s_dirty = true;
    }
    if (seq::currentPattern() != s_pat) selectPattern(seq::currentPattern());
  }
  if (!usesPages(s_view)) return;
  const int8_t pos = playPos(s_sel);
  if (pos < 0) return;
  const int page = pos / kPageSteps;
  if (page != s_page) {
    s_page = page;
    s_dirty = true;
  }
}

// Glass: 16 hues round the wheel, green highlight. Flat: eight solid
// colours in two rows of the track grid, white highlight.
void applyTheme() {
  gfx::setTheme(P->theme);
  if (P->theme == 1) {
    const RGB flat[8] = {kOrange, kBlue, kGreen, kYellow, kRed, {0x9B, 0x6B, 0xFF}, {0x20, 0xC8, 0xE0}, kPink};
    for (int i = 0; i < kTracks; ++i) s_trackColors[i] = flat[i % 8];
    kHi = gfx::kWhite;
  } else if (P->theme == 2) {  // studio: muted clip-like pastels, amber selection
    for (int i = 0; i < kTracks; ++i) s_trackColors[i] = hsv(fmodf(10.f + i * 22.5f, 360.f), 0.5f, 0.92f);
    kHi = {0xFF, 0xA8, 0x2E};
  } else {
    for (int i = 0; i < kTracks; ++i) s_trackColors[i] = hsv(fmodf(18.f + i * 22.5f, 360.f), 0.78f, 1.f);
    kHi = {0x30, 0xD1, 0x58};
  }
  s_bgTrack = -1;
  s_dirty = true;
}

}  // namespace

void begin(Project *project, MidiOut *out) {
  P = project;
  M = out;
  s_hist = static_cast<HistoryEntry *>(ps_calloc(kHistory, sizeof(HistoryEntry)));
  gfx::begin();
  applyTheme();
  selectTrack(0);
  draw();
}

void show(uint8_t view, uint8_t track) {
  // Test hook extras: track | 0x20 = glass, 0x40 = flat, 0x60 = studio.
  if (track & 0x60) {
    P->theme = ((track & 0x60) >> 5) - 1;
    applyTheme();
    track &= 0x1F;
  }
  selectTrack(track);
  if (view == V_VALUE) openValue(F_BPM);
  else if (view <= V_TOOLS || view == V_AUTO || view == V_NAME || (view >= V_BLE && view <= V_RHYTHM)) openView(View(view));
  else if (view == V_MENU) {
    s_menuFrom = V_PADS;
    openView(V_MENU);
  }
  draw();
}

void update() {
  // Handle every queued touch at the time it happened, then let a finger that
  // is still down advance its holds and repeats.
  static touch::Point finger{};
  static bool down = false;
  touch::Event e;
  while (touch::next(e)) {
    s_evT = e.t;
    finger.x = e.x;
    finger.y = e.y;
    s_finger = finger;
    if (e.type == touch::Event::Down) finishTransition();
    switch (e.type) {
      case touch::Event::Down:
        down = true;
        if (int32_t(e.t - s_guardUntil) >= 0) beginPress(finger);  // else ignored until it lifts
        break;
      case touch::Event::Move:
        if (s_press.active) movePress(finger);
        break;
      case touch::Event::Up:
        down = false;
        if (s_press.active) endPress();
        break;
    }
  }
  const uint32_t now = millis();
  static uint32_t lastHold = 0;
  if (down && s_press.active && now - lastHold >= 10) {
    lastHold = now;
    s_evT = now;
    movePress(finger);
  }

  if (s_toast[0] && now - s_toastAt >= kToastMs) {
    s_toast[0] = 0;
    s_dirty = true;
  }
  if (s_armedAt && now - s_armedAt >= 2000) {
    s_armedAt = 0;
    s_dirty = true;
  }
  const uint32_t sc = seq::stepCounter();
  if (sc != s_lastStepCounter) {
    s_lastStepCounter = sc;
    // Only views that show the playhead need redrawing on every step.
    const bool showsSteps = usesPages(s_view) || s_view == V_SONG || s_view == V_STEP || s_view == V_TOOLS ||
                            s_view == V_TRACKS || s_view == V_ARP;
    static bool wasPlaying = false;
    if (showsSteps || seq::playing() != wasPlaying) s_dirty = true;
    wasPlaying = seq::playing();
  }
  followPlayhead(now);
  static uint16_t lastExt = 0;
  if (P->clockExt && seq::externalBpm() != lastExt) {  // incoming tempo shown in the top bar
    lastExt = seq::externalBpm();
    s_dirty = true;
  }
  if (s_recordAt && seq::currentPattern() >= 0 && now - s_recordAt > 30) {  // Play has been handled by now
    s_recordAt = 0;
    seq::record(true);
    s_dirty = true;
  }
  static uint32_t lastRecorded = 0;
  if (seq::recorded() != lastRecorded) {
    lastRecorded = seq::recorded();
    changed();
  }
  static uint32_t bleChanges = 0;
  if (ble::changes() != bleChanges) {
    bleChanges = ble::changes();
    if (ble::state() == ble::State::Connected) toast("bluetooth connected");
    if (s_view == V_BLE || s_view == V_INFO) s_dirty = true;
  }
  static bool wasUnsaved = false, wasRec = false;
  if (storage::unsaved() != wasUnsaved || seq::recording() != wasRec) {
    wasUnsaved = storage::unsaved();
    wasRec = seq::recording();
    s_dirty = true;
  }
  const bool usb = M->connected();
  if (usb != s_lastUsb) {
    s_lastUsb = usb;
    s_dirty = true;
  }
  static uint32_t lastBeat = 0;
  static int8_t lastPos = -1;
  if (seq::playing()) {
    if (seq::beat() != lastBeat) {
      lastBeat = seq::beat();
      s_beatAt = now;
      s_dirty |= s_view != V_INFO && s_view != V_MENU;
    }
    const int8_t pos = playPos(s_sel);
    if (pos != lastPos && pos >= 0 && stepOn(part().steps[pos]) && !cfg().muted) s_hitAt = now;
    lastPos = pos;
  } else {
    lastPos = -1;
  }
  if (s_trans.kind != Transition::None) {
    stepTransition();
    if (s_trans.kind == Transition::None && seq::playing()) s_dirty = true;  // catch up with the playhead
    return;
  }
  static bool wasMoving = false;
  const bool moving = animating();
  if (moving || wasMoving) s_dirty = true;  // and one more frame, to land on the final state
  wasMoving = moving;
  if (s_dirty) {
    s_dirty = false;
    const uint32_t started = millis();
    draw();
    s_drawMs = millis() - started;
  }
}

void freeze(int percent) {
  s_freeze = percent;
  s_dirty = true;
}

uint32_t drawMs() { return s_drawMs; }
uint32_t drawPhase(int i) { return s_phase[i]; }

}  // namespace ui
