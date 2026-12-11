#include "pattern.h"

#include <initializer_list>
#include <stdio.h>
#include <string.h>

uint8_t defaultGate(TrackType t) { return t == TrackType::Drum ? 6 : 18; }

static void initTrack(TrackConfig &t, const char *name, TrackType type, uint8_t ch, uint8_t note) {
  memset(&t, 0, sizeof(t));
  strncpy(t.name, name, sizeof(t.name) - 1);
  t.type = type;
  t.channel = ch;
  t.note = note;
  t.program = kNoProgram;
}

void clearPattern(Project &p, int pattern) {
  PatternData &d = p.patterns[pattern];
  memset(&p.autos[pattern], 0, sizeof(PatternAuto));
  memset(&p.chords[pattern], 0, sizeof(PatternChords));
  memset(&p.grooves[pattern], 0, sizeof(PatternGrooves));
  for (int t = 0; t < kTracks; ++t) {
    TrackSeq &ts = d.tracks[t];
    ts.length = kPageSteps;  // one bar of 1/16
    ts.rate = 1;
    for (Step &s : ts.steps) {
      s.flags = 0;
      s.note = p.cfg[t].note;
      s.vel = 100;
      s.gate = defaultGate(p.cfg[t].type);
    }
  }
}

bool patternEmpty(const Project &p, int pattern) {
  for (const auto &track : p.autos[pattern].v) {
    for (const auto &lane : track) {
      for (uint8_t v : lane) {
        if (v) return false;
      }
    }
  }
  for (const TrackSeq &ts : p.patterns[pattern].tracks) {
    for (const Step &s : ts.steps) {
      if (stepOn(s)) return false;
    }
  }
  return true;
}

int stepNotes(const Project &p, int pattern, int track, int step, uint8_t out[kVoices]) {
  const Step &s = p.patterns[pattern].tracks[track].steps[step];
  if (!stepOn(s)) return 0;
  int n = 0;
  out[n++] = s.note;
  if (p.cfg[track].type == TrackType::Chord) {
    for (uint8_t v : p.chords[pattern].v[track][step]) {
      if (v) out[n++] = uint8_t(v - 1);
    }
  }
  return n;
}

bool hasNote(const Project &p, int pattern, int track, int step, int note) {
  uint8_t notes[kVoices];
  const int n = stepNotes(p, pattern, track, step, notes);
  for (int i = 0; i < n; ++i) {
    if (notes[i] == note) return true;
  }
  return false;
}

void addNote(Project &p, int pattern, int track, int step, uint8_t note) {
  Step &s = p.patterns[pattern].tracks[track].steps[step];
  uint8_t *extra = p.chords[pattern].v[track][step];
  if (!stepOn(s) || p.cfg[track].type != TrackType::Chord) {
    memset(extra, 0, kVoices - 1);
    s.note = note;
    setStepOn(s, true);
    return;
  }
  if (hasNote(p, pattern, track, step, note)) return;
  for (int i = 0; i < kVoices - 1; ++i) {
    if (extra[i] && i < kVoices - 2) continue;
    extra[i] = uint8_t(note + 1);
    return;
  }
}

void removeNote(Project &p, int pattern, int track, int step, uint8_t note) {
  uint8_t notes[kVoices];
  const int n = stepNotes(p, pattern, track, step, notes);
  Step &s = p.patterns[pattern].tracks[track].steps[step];
  uint8_t *extra = p.chords[pattern].v[track][step];
  if (n <= 1) {
    if (n == 1 && notes[0] == note) setStepOn(s, false);
    return;
  }
  int kept = 0;
  memset(extra, 0, kVoices - 1);
  for (int i = 0; i < n; ++i) {
    if (notes[i] == note) continue;
    if (kept == 0) s.note = notes[i];
    else extra[kept - 1] = uint8_t(notes[i] + 1);
    ++kept;
  }
}

void transposeStep(Project &p, int pattern, int track, int step, int note) {
  Step &s = p.patterns[pattern].tracks[track].steps[step];
  const int by = note - s.note;
  s.note = uint8_t(note);
  for (uint8_t &v : p.chords[pattern].v[track][step]) {
    if (!v) continue;
    const int moved = v - 1 + by;
    v = uint8_t((moved < 0 ? 0 : (moved > 126 ? 126 : moved)) + 1);
  }
}

int laneCc(const Project &p, int track, int lane) {
  static const uint8_t kDefault[kLanes] = {74, 71};
  const int cc = p.autoCc[track][lane] & 0x7F;
  return cc ? cc : kDefault[lane];
}

int nextPoint(const uint8_t *lane, int len, int step) {
  for (int d = 1; d < len; ++d) {
    if (lane[(step + d) % len]) return d;
  }
  return 0;
}

int autoValue(const uint8_t *lane, int len, int step, bool smooth) {
  if (lane[step]) return lane[step] - 1;
  for (int back = 1; back < len; ++back) {
    const int from = (step - back + len) % len;
    if (!lane[from]) continue;
    const int a = lane[from] - 1;
    const int gap = nextPoint(lane, len, from);
    if (!smooth || !gap) return a;
    return a + (lane[(from + gap) % len] - 1 - a) * back / gap;
  }
  return -1;
}

const char *ccName(int cc) {
  switch (cc) {
    case 1: return "mod";
    case 7: return "volume";
    case 10: return "pan";
    case 71: return "reso";
    case 72: return "release";
    case 73: return "attack";
    case 74: return "cutoff";
    case 91: return "reverb";
    default: return nullptr;
  }
}

uint32_t patternTicks(const PatternData &d) {
  uint32_t longest = 0;
  for (const TrackSeq &ts : d.tracks) {
    const uint32_t t = uint32_t(ts.length ? ts.length : kPageSteps) * rateTicks(ts.rate);
    if (t > longest) longest = t;
  }
  return longest ? longest : uint32_t(kPageSteps * kTicksPer16th);
}

static void set(TrackSeq &t, int step, uint8_t vel, uint8_t note = 0) {
  Step &s = t.steps[step];
  setStepOn(s, true);
  s.vel = vel;
  if (note) s.note = note;
}

// Drums on channel 10 with General MIDI note numbers; melodic tracks on 1-8.
void loadDefaultProject(Project &p) {
  memset(&p, 0, sizeof(p));
  p.bpm = 120;
  p.swing = 50;
  p.songMode = 0;
  p.chainLen = 1;
  p.chain[0] = 0;

  TrackConfig *c = p.cfg;
  initTrack(c[0], "Kick", TrackType::Drum, 10, 36);
  initTrack(c[1], "Snare", TrackType::Drum, 10, 38);
  initTrack(c[2], "CHat", TrackType::Drum, 10, 42);
  initTrack(c[3], "OHat", TrackType::Drum, 10, 46);
  initTrack(c[4], "Clap", TrackType::Drum, 10, 39);
  initTrack(c[5], "Tom", TrackType::Drum, 10, 45);
  initTrack(c[6], "Rim", TrackType::Drum, 10, 37);
  initTrack(c[7], "Cowbell", TrackType::Drum, 10, 56);
  initTrack(c[8], "Bass", TrackType::Lead, 2, 36);
  initTrack(c[9], "Lead", TrackType::Lead, 1, 60);
  initTrack(c[10], "Pad", TrackType::Lead, 3, 48);
  initTrack(c[11], "Arp", TrackType::Lead, 4, 72);
  initTrack(c[12], "Keys", TrackType::Lead, 5, 60);
  initTrack(c[13], "Pluck", TrackType::Lead, 6, 67);
  initTrack(c[14], "FX", TrackType::Lead, 7, 60);
  initTrack(c[15], "Aux", TrackType::Lead, 8, 60);

  for (int i = 0; i < kPatterns; ++i) clearPattern(p, i);

  TrackSeq *t = p.patterns[0].tracks;
  for (int s : {0, 4, 8, 12}) set(t[0], s, 110);
  for (int s : {4, 12}) set(t[1], s, 100);
  for (int s = 0; s < kPageSteps; s += 2) set(t[2], s, (s % 4 == 0) ? 90 : 65);
  for (int s : {6, 14}) set(t[3], s, 80);
  set(t[8], 0, 110, 36);
  set(t[8], 3, 90, 36);
  set(t[8], 6, 100, 39);
  set(t[8], 8, 110, 36);
  set(t[8], 11, 90, 43);
  set(t[8], 14, 100, 46);
}

namespace {
struct Scale {
  const char *name;
  uint16_t mask;  // bit n = semitone n above the root
};
const Scale kScaleTable[kScales] = {
    {"chromatic", 0xFFF}, {"major", 0xAB5},     {"minor", 0x5AD},     {"dorian", 0x6AD},
    {"mixolydian", 0x6B5}, {"pent major", 0x295}, {"pent minor", 0x4A9}, {"blues", 0x4E9},
};
}  // namespace

const char *scaleName(uint8_t scale) { return kScaleTable[scale % kScales].name; }

bool inScale(int note, uint8_t root, uint8_t scale) {
  if (note < 0 || note > 127) return false;
  return kScaleTable[scale % kScales].mask & (1u << ((note - root + 120) % 12));
}

int rateTicks(uint8_t rate) {
  static const int kTicks[4] = {kTicksPer16th / 2, kTicksPer16th, kTicksPer16th * 2, kTicksPer16th * 4};
  return kTicks[rate & 3];
}

const char *rateName(uint8_t rate) {
  static const char *kNames[4] = {"1/32", "1/16", "1/8", "1/4"};
  return kNames[rate & 3];
}

void noteName(uint8_t note, char *out, int len) {
  static const char *kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  snprintf(out, len, "%s%d", kNames[note % 12], note / 12 - 1);
}
