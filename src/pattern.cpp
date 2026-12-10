#include "pattern.h"

#include <initializer_list>
#include <stdio.h>
#include <string.h>

uint8_t defaultGate(TrackType t) { return t == TrackType::Drum ? 6 : 18; }

static void initTrack(Track &t, const char *name, TrackType type, uint8_t ch, uint8_t note) {
  memset(&t, 0, sizeof(t));
  strncpy(t.name, name, sizeof(t.name) - 1);
  t.type = type;
  t.channel = ch;
  t.length = kSteps;
  t.note = note;
  t.program = kNoProgram;
  for (Step &s : t.steps) {
    s.note = note;
    s.vel = 100;
    s.gate = defaultGate(type);
  }
}

static void set(Track &t, int step, uint8_t vel, uint8_t note = 0) {
  Step &s = t.steps[step];
  s.on = 1;
  s.vel = vel;
  if (note) {
    s.note = note;
  }
}

// Drums on channel 10 with General MIDI note numbers; melodic tracks on 1-8.
void loadDefaultPattern(Pattern &p) {
  memset(&p, 0, sizeof(p));
  p.bpm = 120;
  p.swing = 50;

  Track *t = p.tracks;
  initTrack(t[0], "Kick", TrackType::Drum, 10, 36);
  initTrack(t[1], "Snare", TrackType::Drum, 10, 38);
  initTrack(t[2], "CHat", TrackType::Drum, 10, 42);
  initTrack(t[3], "OHat", TrackType::Drum, 10, 46);
  initTrack(t[4], "Clap", TrackType::Drum, 10, 39);
  initTrack(t[5], "Tom", TrackType::Drum, 10, 45);
  initTrack(t[6], "Rim", TrackType::Drum, 10, 37);
  initTrack(t[7], "Cowbell", TrackType::Drum, 10, 56);
  initTrack(t[8], "Bass", TrackType::Lead, 2, 36);
  initTrack(t[9], "Lead", TrackType::Lead, 1, 60);
  initTrack(t[10], "Pad", TrackType::Lead, 3, 48);
  initTrack(t[11], "Arp", TrackType::Lead, 4, 72);
  initTrack(t[12], "Keys", TrackType::Lead, 5, 60);
  initTrack(t[13], "Pluck", TrackType::Lead, 6, 67);
  initTrack(t[14], "FX", TrackType::Lead, 7, 60);
  initTrack(t[15], "Aux", TrackType::Lead, 8, 60);

  for (int s : {0, 4, 8, 12}) set(t[0], s, 110);
  for (int s : {4, 12}) set(t[1], s, 100);
  for (int s = 0; s < kSteps; s += 2) set(t[2], s, (s % 4 == 0) ? 90 : 65);
  for (int s : {6, 14}) set(t[3], s, 80);

  set(t[8], 0, 110, 36);
  set(t[8], 3, 90, 36);
  set(t[8], 6, 100, 39);
  set(t[8], 8, 110, 36);
  set(t[8], 11, 90, 43);
  set(t[8], 14, 100, 46);
}

void noteName(uint8_t note, char *out, int len) {
  static const char *kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  snprintf(out, len, "%s%d", kNames[note % 12], note / 12 - 1);
}
