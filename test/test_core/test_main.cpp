// MIT License - Copyright (c) fintonlabs.com
// Host tests for the data model and the save format: pio test -e native
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>

#include "ble_midi_codec.h"
#include "codec.h"
#include "pattern.h"

static Project p;
void setUp() { loadDefaultProject(p); }
void tearDown() {}

static void roundTrip(const uint8_t *in, size_t n) {
  const size_t cap = codec::packBound(n);
  uint8_t *packed = static_cast<uint8_t *>(malloc(cap)), *out = static_cast<uint8_t *>(malloc(n + 1));
  const size_t len = codec::pack(in, n, packed, cap);
  TEST_ASSERT_TRUE(n == 0 || len > 0);
  TEST_ASSERT_TRUE(codec::unpack(packed, len, out, n));
  TEST_ASSERT_EQUAL_MEMORY(in, out, n ? n : 1);
  if (len > 1) TEST_ASSERT_FALSE(codec::unpack(packed, len - 1, out, n));  // cut short
  TEST_ASSERT_FALSE(codec::unpack(packed, len, out, n + 1));               // wrong size
  free(packed);
  free(out);
}

void test_codec_round_trips() {
  static uint8_t buf[200000];
  memset(buf, 0, sizeof(buf));
  roundTrip(buf, sizeof(buf));
  srand(7);
  for (auto &b : buf) b = uint8_t(rand());
  for (size_t n : {1u, 2u, 3u, 4u, 5u, 127u, 128u, 129u, 130u, 65535u, 65536u, 200000u}) roundTrip(buf, n);
  for (int round = 0; round < 200; ++round) {  // runs mixed with noise
    size_t i = 0;
    while (i < 5000) {
      const size_t len = 1 + rand() % 300;
      const bool noise = rand() & 1;
      for (size_t k = 0; k < len && i < 5000; ++k, ++i) buf[i] = noise ? uint8_t(rand()) : 0;
    }
    roundTrip(buf, 5000);
  }
}

void test_project_packs_small() {
  roundTrip(reinterpret_cast<uint8_t *>(&p), sizeof(p));
  static uint8_t out[sizeof(Project) + sizeof(Project) / 64];
  const size_t n = codec::pack(reinterpret_cast<uint8_t *>(&p), sizeof(p), out, sizeof(out));
  TEST_ASSERT_LESS_THAN(8000, n);
}

void test_crc() { TEST_ASSERT_EQUAL_HEX32(0xCBF43926, codec::crc32(reinterpret_cast<const uint8_t *>("123456789"), 9)); }

void test_old_saves_keep_their_layout() {
  // Files written by earlier versions are prefixes of Project: these must never move.
  TEST_ASSERT_EQUAL(0, offsetof(Project, bpm));
  TEST_ASSERT_EQUAL(69 + 16 * 13, offsetof(Project, patterns));
  TEST_ASSERT_EQUAL(offsetof(Project, patterns) + 16 * 16 * 258, offsetof(Project, keyRoot));
  TEST_ASSERT_EQUAL(offsetof(Project, keyRoot) + 32, offsetof(Project, autoCc));
  TEST_ASSERT_EQUAL(offsetof(Project, autoCc) + 32, offsetof(Project, autos));
  TEST_ASSERT_EQUAL(offsetof(Project, autos) + 32768, offsetof(Project, chords));
  TEST_ASSERT_LESS_OR_EQUAL(offsetof(Project, keyRoot), kProjectMinSize - 0);
}

void test_step_flags_do_not_mix() {
  Step s{};
  setStepRepeats(s, 4);
  setStepChance(s, 7);
  setStepOn(s, true);
  TEST_ASSERT_TRUE(stepOn(s));
  TEST_ASSERT_EQUAL(4, stepRepeats(s));
  TEST_ASSERT_EQUAL(7, stepChance(s));
  setStepOn(s, false);
  TEST_ASSERT_EQUAL(4, stepRepeats(s));
  TEST_ASSERT_EQUAL(100, chancePercent(0));
  TEST_ASSERT_EQUAL(13, chancePercent(7));
}

void test_chords() {
  const int pat = 1, tr = 9;
  uint8_t n[kVoices];
  p.cfg[tr].type = TrackType::Chord;
  TEST_ASSERT_EQUAL(0, stepNotes(p, pat, tr, 0, n));
  for (int note : {60, 64, 67, 67, 71}) addNote(p, pat, tr, 0, note);
  TEST_ASSERT_EQUAL(4, stepNotes(p, pat, tr, 0, n));
  TEST_ASSERT_EQUAL(71, n[3]);
  addNote(p, pat, tr, 0, 72);  // full: the last one gives way
  TEST_ASSERT_EQUAL(4, stepNotes(p, pat, tr, 0, n));
  TEST_ASSERT_EQUAL(72, n[3]);
  transposeStep(p, pat, tr, 0, 62);
  TEST_ASSERT_TRUE(hasNote(p, pat, tr, 0, 66));
  removeNote(p, pat, tr, 0, 62);  // removing the first promotes the next
  TEST_ASSERT_EQUAL(3, stepNotes(p, pat, tr, 0, n));
  TEST_ASSERT_EQUAL(66, n[0]);
  p.cfg[tr].type = TrackType::Lead;  // a lead track plays only the first
  TEST_ASSERT_EQUAL(1, stepNotes(p, pat, tr, 0, n));
  addNote(p, pat, tr, 0, 50);
  TEST_ASSERT_EQUAL(1, stepNotes(p, pat, tr, 0, n));
  TEST_ASSERT_EQUAL(50, n[0]);
  removeNote(p, pat, tr, 0, 50);
  TEST_ASSERT_EQUAL(0, stepNotes(p, pat, tr, 0, n));
}

void test_automation_values() {
  uint8_t lane[kSteps] = {};
  TEST_ASSERT_EQUAL(-1, autoValue(lane, 16, 5, true));
  lane[0] = 1;       // value 0
  lane[8] = 81;      // value 80
  TEST_ASSERT_EQUAL(40, autoValue(lane, 16, 4, true));
  TEST_ASSERT_EQUAL(0, autoValue(lane, 16, 4, false));
  TEST_ASSERT_EQUAL(40, autoValue(lane, 16, 12, true));  // wraps back towards step 0
  TEST_ASSERT_EQUAL(8, nextPoint(lane, 16, 8));
}

void test_patterns() {
  TEST_ASSERT_FALSE(patternEmpty(p, 0));
  TEST_ASSERT_TRUE(patternEmpty(p, 1));
  p.autos[1].v[3][1][63] = 5;
  TEST_ASSERT_FALSE(patternEmpty(p, 1));
  clearPattern(p, 1);
  TEST_ASSERT_TRUE(patternEmpty(p, 1));
  TEST_ASSERT_EQUAL(16 * kTicksPer16th, patternTicks(p.patterns[1]));
  p.patterns[1].tracks[2].length = 64;
  p.patterns[1].tracks[2].rate = 3;
  TEST_ASSERT_EQUAL(64 * kPpqn, patternTicks(p.patterns[1]));
}

void test_scales() {
  TEST_ASSERT_TRUE(inScale(60, 0, 1));
  TEST_ASSERT_FALSE(inScale(61, 0, 1));
  TEST_ASSERT_TRUE(inScale(61, 9, 1));  // C# is in A major
  TEST_ASSERT_FALSE(inScale(-1, 0, 0));
  char buf[8];
  noteName(60, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("C4", buf);
}

static int s_n;
static uint8_t s_msgs[16][3];
static void collect(const uint8_t *m, uint8_t len) {
  memset(s_msgs[s_n], 0, 3);
  memcpy(s_msgs[s_n++], m, len);
}

void test_ble_midi_packets() {
  ble_midi::Packer pk(60);
  const uint8_t on[3] = {0x91, 60, 100}, clock[1] = {0xF8}, pgm[2] = {0xC2, 5};
  TEST_ASSERT_TRUE(pk.add(on, 3, 1000));
  TEST_ASSERT_TRUE(pk.add(clock, 1, 1001));
  TEST_ASSERT_TRUE(pk.add(pgm, 2, 1002));
  TEST_ASSERT_EQUAL_HEX8(0x80 | (1000 >> 7), pk.data()[0]);
  TEST_ASSERT_EQUAL_HEX8(0x80 | (1000 & 127), pk.data()[1]);
  TEST_ASSERT_FALSE(pk.add(on, 3, 1024));  // the header would differ
  s_n = 0;
  ble_midi::parse(pk.data(), pk.size(), collect);
  TEST_ASSERT_EQUAL(3, s_n);
  TEST_ASSERT_EQUAL_MEMORY(on, s_msgs[0], 3);
  TEST_ASSERT_EQUAL_HEX8(0xF8, s_msgs[1][0]);
  TEST_ASSERT_EQUAL_MEMORY(pgm, s_msgs[2], 2);

  // Running status, with and without a timestamp, then a cut-off message.
  const uint8_t running[] = {0x80, 0x81, 0x90, 60, 1, 62, 2, 0x82, 64, 3, 0x83, 0x90, 65};
  s_n = 0;
  ble_midi::parse(running, sizeof(running), collect);
  TEST_ASSERT_EQUAL(3, s_n);
  TEST_ASSERT_EQUAL(64, s_msgs[2][1]);
  // SysEx is skipped, the note after it is not.
  const uint8_t sysex[] = {0x80, 0x81, 0xF0, 1, 2, 3, 0x82, 0xF7, 0x83, 0x80, 60, 0};
  s_n = 0;
  ble_midi::parse(sysex, sizeof(sysex), collect);
  TEST_ASSERT_EQUAL(1, s_n);
  TEST_ASSERT_EQUAL_HEX8(0x80, s_msgs[0][0]);
  for (int i = 0; i < 100000; ++i) {  // noise must never read out of bounds or overflow
    uint8_t junk[24];
    for (auto &b : junk) b = uint8_t(rand());
    s_n = 0;
    ble_midi::parse(junk, rand() % 25, [](const uint8_t *, uint8_t len) { TEST_ASSERT_LESS_OR_EQUAL(3, len); });
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_codec_round_trips);
  RUN_TEST(test_project_packs_small);
  RUN_TEST(test_crc);
  RUN_TEST(test_old_saves_keep_their_layout);
  RUN_TEST(test_step_flags_do_not_mix);
  RUN_TEST(test_chords);
  RUN_TEST(test_automation_values);
  RUN_TEST(test_patterns);
  RUN_TEST(test_scales);
  RUN_TEST(test_ble_midi_packets);
  return UNITY_END();
}
