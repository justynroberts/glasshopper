#pragma once
#include <stdint.h>

// Project data shared by the sequencer (reads, core 0) and the UI (writes,
// core 1). Fields are single bytes so a concurrent read never sees a torn
// value; a step edited mid-tick simply takes effect on the next pass.
//
// A project has 16 tracks (sound settings) and 16 patterns. Each pattern
// holds, per track, its own steps, length and rate. A chain of pattern
// numbers makes a song.

constexpr int kTracks = 16;
constexpr int kPatterns = 16;
constexpr int kSteps = 64;  // per track per pattern: four pages of 16
constexpr int kPageSteps = 16;
constexpr int kChainMax = 64;
constexpr int kVoices = 4;  // notes per step on a chord track
constexpr int kLanes = 2;  // automation lanes per track
constexpr int kPpqn = 96;                 // engine resolution
constexpr int kTicksPer16th = kPpqn / 4;  // 24
constexpr uint8_t kNoProgram = 0xFF;

enum class TrackType : uint8_t { Drum = 0, Lead = 1, Chord = 2 };  // Chord: up to kVoices notes per step

struct Step {
  // bit 0 on; bits 1-2 repeats - 1 (ratchet, 1..4 hits); bits 3-5 chance
  // level (0 = always .. 7 = 1 in 8). Older saves stored 0/1 here, which
  // reads as on/off with one hit, always.
  uint8_t flags;
  uint8_t note;  // every step carries its note; drum tracks keep them all on TrackConfig::note
  uint8_t vel;   // 1..127
  uint8_t gate;  // length in 1/16-step ticks (24 = a whole step); scaled by the rate
};

inline bool stepOn(const Step &s) { return s.flags & 1; }
inline void setStepOn(Step &s, bool on) { s.flags = on ? (s.flags | 1) : (s.flags & ~1); }
inline int stepRepeats(const Step &s) { return ((s.flags >> 1) & 3) + 1; }
inline void setStepRepeats(Step &s, int n) { s.flags = (s.flags & ~0x06) | (((n - 1) & 3) << 1); }
inline int stepChance(const Step &s) { return (s.flags >> 3) & 7; }  // 0 = 100%
inline void setStepChance(Step &s, int c) { s.flags = (s.flags & ~0x38) | ((c & 7) << 3); }
inline int chancePercent(int level) { return 100 - level * 25 / 2; }  // 100, 88 .. 13

// Sound settings, shared by every pattern.
struct TrackConfig {
  char name[8];
  TrackType type;
  uint8_t channel;  // 1..16
  uint8_t note;     // drum sound, or the root for new lead steps
  uint8_t muted;
  uint8_t program;  // 0..127, or kNoProgram; sent on Play and with "pgm"
};

// One track's part in one pattern.
struct TrackSeq {
  uint8_t length;  // 1..64 steps; tracks of different lengths run polymetric
  uint8_t rate;    // step length: 0 = 1/32, 1 = 1/16, 2 = 1/8, 3 = 1/4
  Step steps[kSteps];
};

struct PatternData {
  TrackSeq tracks[kTracks];
};

// Automation for one pattern: a control change value per step, stored as
// value + 1 so that 0 means "no point here".
struct PatternAuto {
  uint8_t v[kTracks][kLanes][kSteps];
};

// The extra notes of chord steps, stored as note + 1 so that 0 means none.
// Step::note is always the first note; there are no gaps between the extras.
struct PatternChords {
  uint8_t v[kTracks][kSteps][kVoices - 1];
};

// How a track plays its held notes in one pattern: the arp page (groove.h).
// All-zero is off, and the default for every field.
struct Groove {
  uint8_t rhythm;   // library id, 0 = none
  uint8_t order;    // groove::Order, 0 = all notes together
  uint8_t rate;     // slot length: rate index + 1, 0 = 1/16
  uint8_t octaves;  // extra octaves, 0..3
  uint8_t gate;     // note length in 5% of a slot, 0 = 75%
  uint8_t flags;    // bit 0: follow each step's own length instead of holding to the next;
                    // bit 1: every chord starts the rhythm again
  uint8_t reserved[2];
};
constexpr uint8_t kGrooveNoHold = 1, kGrooveRestart = 2;
struct PatternGrooves {
  Groove t[kTracks];
};

struct Project {
  uint16_t bpm;      // 40..240
  uint8_t swing;     // 50..75 (%), delays every second step
  uint8_t songMode;  // 1 = play the chain, 0 = loop the current pattern
  uint8_t chainLen;  // 1..kChainMax
  uint8_t chain[kChainMax];
  TrackConfig cfg[kTracks];
  PatternData patterns[kPatterns];
  // Fields from here on were added later. All-zero is the default, so older
  // saves (shorter) load with them zeroed; take new fields from `reserved`.
  uint8_t keyRoot;      // 0..11 (C..B)
  uint8_t scale;        // index into the scale table; 0 = chromatic (no key)
  uint8_t clockExt;     // 1 = follow incoming MIDI clock and Start/Stop
  uint8_t clockOutOff;  // 1 = don't send clock and Start/Stop
  uint8_t theme;        // 0 = glass, 1 = flat, 2 = studio
  uint8_t motionOff;    // 1 = no animations
  uint8_t reserved[26];
  uint8_t autoCc[kTracks][kLanes];  // bits 0-6 CC number (0 = the lane's default), bit 7 = stepped, not smooth
  PatternAuto autos[kPatterns];
  PatternChords chords[kPatterns];
  PatternGrooves grooves[kPatterns];
};

// Smallest saved project still accepted: the layout before keyRoot.
constexpr uint32_t kProjectMinSize = 66325;

void loadDefaultProject(Project &p);
void clearPattern(Project &p, int pattern);  // no steps or automation, notes on each track's root
bool patternEmpty(const Project &p, int pattern);

// Notes of a step: 0 when it is off, more than one only on chord tracks.
int stepNotes(const Project &p, int pattern, int track, int step, uint8_t out[kVoices]);
bool hasNote(const Project &p, int pattern, int track, int step, int note);
void addNote(Project &p, int pattern, int track, int step, uint8_t note);     // a full chord replaces its last note
void removeNote(Project &p, int pattern, int track, int step, uint8_t note);  // the last one turns the step off
void transposeStep(Project &p, int pattern, int track, int step, int note);   // move the first note here, the rest along

int laneCc(const Project &p, int track, int lane);  // 74 cutoff and 71 resonance unless changed
inline bool laneSmooth(const Project &p, int track, int lane) { return !(p.autoCc[track][lane] & 0x80); }
int nextPoint(const uint8_t *lane, int len, int step);  // steps from `step` to the next point, wrapping; 0 = none
int autoValue(const uint8_t *lane, int len, int step, bool smooth);  // value in force at a step; -1 = none
const char *ccName(int cc);  // "cutoff", or nullptr
uint32_t patternTicks(const PatternData &d);  // duration: the longest track
int rateTicks(uint8_t rate);                  // engine ticks per step for a rate index
const char *rateName(uint8_t rate);           // "1/16"
uint8_t defaultGate(TrackType t);

constexpr int kScales = 8;
const char *scaleName(uint8_t scale);  // "major"
bool inScale(int note, uint8_t root, uint8_t scale);
void noteName(uint8_t note, char *out, int len);  // 60 -> "C4"
