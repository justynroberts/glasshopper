// MIT License - Copyright (c) fintonlabs.com
#pragma once
#include <stdint.h>

#include "pattern.h"

// Arpeggiator and rhythm patterns for lead and chord tracks. While a track's
// Groove is on, a step that is on no longer sounds by itself: it sets the chord
// being held, and the groove decides when and how its notes are played.
//
// A rhythm is a string with one character per slot:
//   x hit   X accented hit   o quiet hit   - hold the last hit   . rest
//   1..8 one note of the chord, counted from the lowest; a..h the same, accented
//   + the whole chord   * the whole chord, accented
// For x, X and o the order setting picks the notes. Numbers past the top of the
// chord carry on an octave up; a single note counts as itself and its fifth.
namespace groove {

struct Rhythm {
  const char *name;
  const char *slots;
  bool triplet;  // made for a triplet speed
};

constexpr int kGroups = 8, kPerGroup = 12;
const char *groupName(int group);
// Ids are stored in projects: group * 16 + index + 1, and 0 for none. Only add, never move.
inline uint8_t rhythmId(int group, int index) { return uint8_t(group * 16 + index + 1); }
const Rhythm *rhythm(uint8_t id);       // nullptr for none
uint8_t stepRhythm(uint8_t id, int dir);  // next or previous in the library, through "none"

enum Order : uint8_t { Chord, Up, Down, UpDown, Played, Pedal, InOut, Random, kOrders };
const char *orderName(uint8_t order);

constexpr int kRates = 6;  // 1/4 1/8 1/8T 1/16 1/16T 1/32
int rateIndex(const Groove &g);
void setRateIndex(Groove &g, int i);
int slotTicks(const Groove &g);
bool tripletRate(int i);
const char *rateName(int i);

constexpr int kGateSteps = 20;  // of 5%
int gateIndex(const Groove &g);  // 1..20
int octaves(const Groove &g);    // 1..4
bool active(const Groove &g, TrackType t);

void pickRhythm(Groove &g, uint8_t id);  // also moves between straight and triplet speeds to suit

struct Slot {
  enum Kind : uint8_t { Rest, Next, One, All } kind;  // Next: the order decides
  uint8_t index;  // One: which chord note, from 0
  int8_t accent;  // -1 quiet, 0, 1 accented
  uint8_t ties;   // slots it is held for after its own
};
int slotCount(const Groove &g);
// With `enter`, a slot inside a held hit gives that hit with what is left of it:
// a chord that arrives there sounds at once.
Slot slotAt(const Groove &g, uint32_t k, bool enter = false);
uint8_t velocity(uint8_t vel, int accent);

// The notes of one hit. `hit` counts the hits since the chord started, `pass`
// the times the rhythm has gone round. Returns how many.
int pick(const Groove &g, const Slot &s, const uint8_t *chord, int count, uint32_t hit, uint32_t pass, uint32_t random,
         uint8_t keyRoot, uint8_t scale, uint8_t out[kVoices]);

// Engine tick, from the start of the pattern, of slot k. Swing moves the middle
// of every pair of track steps, and the slots inside stretch along with it.
uint32_t slotStart(const Groove &g, uint32_t k, uint32_t stepTicks, uint32_t swingTicks);

}  // namespace groove
