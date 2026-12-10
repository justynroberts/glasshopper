#pragma once
#include <stdint.h>

// Pattern data shared by the sequencer (reads, core 0) and the UI (writes,
// core 1). Fields are single bytes so a concurrent read never sees a torn
// value; a step edited mid-tick simply takes effect on the next pass.

constexpr int kTracks = 16;
constexpr int kSteps = 16;
constexpr int kPpqn = 96;                 // engine resolution
constexpr int kTicksPer16th = kPpqn / 4;  // 24
constexpr uint8_t kNoProgram = 0xFF;

enum class TrackType : uint8_t { Drum = 0, Lead = 1 };

struct Step {
  uint8_t on;
  uint8_t note;  // every step carries its note; drum tracks keep them all on Track::note
  uint8_t vel;   // 1..127
  uint8_t gate;  // length in engine ticks (24 = one 16th)
};

struct Track {
  char name[8];
  TrackType type;
  uint8_t channel;  // 1..16
  uint8_t length;   // 1..16 steps; tracks of different lengths run polymetric
  uint8_t note;     // drum sound, or the root for new lead steps
  uint8_t muted;
  uint8_t program;  // 0..127, or kNoProgram; sent on Play and with "send pgm"
  Step steps[kSteps];
};

struct Pattern {
  uint16_t bpm;   // 40..240
  uint8_t swing;  // 50..75 (%), delays every second 16th
  Track tracks[kTracks];
};

void loadDefaultPattern(Pattern &p);
uint8_t defaultGate(TrackType t);
void noteName(uint8_t note, char *out, int len);  // 60 -> "C4"
