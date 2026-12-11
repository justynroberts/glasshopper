#include "sequencer.h"

#include <Arduino.h>
#include <algorithm>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "groove.h"

namespace seq {
namespace {

MidiOut *s_out = nullptr;
Project *s_proj = nullptr;

TaskHandle_t s_task = nullptr;
esp_timer_handle_t s_timer = nullptr;
QueueHandle_t s_previewQ = nullptr;

volatile bool s_playing = false;
volatile bool s_startReq = false;
volatile bool s_stopReq = false;
volatile uint32_t s_tickUs = 5208;  // 120 BPM
volatile int8_t s_pos[kTracks];
volatile uint32_t s_stepCounter = 0;

volatile int s_cur = 0;        // pattern playing
volatile int s_next = -1;      // pattern queued for the end of this one (pattern mode)
volatile int s_chainPos = 0;   // chain entry playing (song mode)
volatile int s_startPattern = 0, s_startChain = 0;

uint32_t s_tick = 0;  // engine ticks since the current pattern started

// External clock: each incoming F8 is worth kPpqn/24 engine ticks.
volatile uint32_t s_extTicks = 0;      // ticks owed by received clocks
volatile int64_t s_lastClockUs = 0;
volatile uint32_t s_clockUs = 20833;   // clock interval averaged over a beat (120 BPM)
// Arrival times of the last 25 clocks. USB delivers clock in bursts, so the
// tempo is measured across a whole beat (24 clocks), not clock to clock.
int64_t s_clockTimes[25];
int s_clockCount = 0;  // valid entries, up to 25
int s_clockHead = 0;
volatile uint32_t s_clocksSeen = 0;

bool external() { return s_proj->clockExt; }
bool clockOut() { return !s_proj->clockExt && !s_proj->clockOutOff; }

struct Pending {
  bool used;
  uint8_t ch;
  uint8_t note;
  int64_t offAtUs;
};
Pending s_pending[64];

struct Msg {
  uint8_t kind;  // 0 preview note, 1 program change, 2 control change
  uint8_t ch, a, b;
};

uint32_t periodUs(uint16_t bpm) { return 60000000UL / (uint32_t(bpm) * kPpqn); }

void releaseDue(int64_t now) {
  for (Pending &p : s_pending) {
    if (p.used && p.offAtUs <= now) {
      s_out->noteOff(p.ch, p.note);
      p.used = false;
    }
  }
}

void releaseAll() {
  for (Pending &p : s_pending) {
    if (p.used) {
      s_out->noteOff(p.ch, p.note);
      p.used = false;
    }
  }
}

// Note-on with a scheduled note-off. A note already sounding on the same
// channel is cut first so overlapping gates never leave hanging notes.
void trigger(uint8_t ch, uint8_t note, uint8_t vel, int64_t lenUs) {
  const int64_t now = esp_timer_get_time();
  Pending *slot = nullptr;
  for (Pending &p : s_pending) {
    if (p.used && p.ch == ch && p.note == note) {
      s_out->noteOff(ch, note);
      p.used = false;
    }
    if (!p.used && !slot) {
      slot = &p;
    }
  }
  if (!slot) {
    return;  // more than 64 notes sounding; drop rather than hang one
  }
  s_out->noteOn(ch, note, vel);
  *slot = {true, ch, note, now + lenUs};
}

// Ratchets: the remaining hits of a step, spread evenly across it.
struct Ratchet {
  uint8_t left, ch, vel, count;
  uint8_t notes[kVoices];
  uint32_t interval, next;  // engine ticks
  int64_t lenUs;
};
Ratchet s_ratchet[kTracks];

volatile uint16_t s_solo = 0;
bool silent(int t) { return s_proj->cfg[t].muted || (s_solo && !(s_solo & (1u << t))); }

// Recording.
volatile bool s_rec = false;
volatile int s_recTrack = 0;
volatile uint32_t s_recorded = 0;
int32_t s_skip[kTracks];  // step just recorded ahead of the playhead: the player heard it already
struct Held {             // notes being held, to measure their length
  bool used;
  uint8_t ch, note, track, pattern, step;
  uint32_t stepTicks;
  int64_t at;
};
Held s_held[16];

// Automation: at a step with a point its value is sent; a smooth lane then
// slides to the next point, sending each value it passes.
struct Ramp {
  bool on;
  uint8_t from, to;
  int16_t last;       // last value sent, -1 = none
  uint32_t pos, len;  // engine ticks
};
Ramp s_ramp[kTracks][kLanes];

void stopRamps() {
  for (auto &track : s_ramp) {
    for (Ramp &r : track) r.on = false, r.last = -1;
  }
}

void automationStep(int t, int pos, int len, uint32_t stepTicks) {
  for (int l = 0; l < kLanes; ++l) {
    const uint8_t *lane = s_proj->autos[s_cur].v[t][l];
    const uint8_t v = lane[pos];
    if (!v) continue;
    Ramp &r = s_ramp[t][l];
    s_out->controlChange(s_proj->cfg[t].channel, laneCc(*s_proj, t, l), v - 1);
    r.last = v - 1;
    r.on = false;
    const int gap = laneSmooth(*s_proj, t, l) ? nextPoint(lane, len, pos) : 0;
    const uint8_t target = gap ? lane[(pos + gap) % len] : 0;
    if (target && target != v) r = {true, uint8_t(v - 1), uint8_t(target - 1), int16_t(v - 1), 0, gap * stepTicks};
  }
}

void advanceRamps() {  // once per engine tick
  for (int t = 0; t < kTracks; ++t) {
    for (int l = 0; l < kLanes; ++l) {
      Ramp &r = s_ramp[t][l];
      if (!r.on) continue;
      if (++r.pos >= r.len || silent(t)) {
        r.on = false;
        continue;
      }
      if (r.pos & 1) continue;  // every second tick (about 5 ms) is smooth enough
      const int v = r.from + (int(r.to) - r.from) * int(r.pos) / int(r.len);
      if (v == r.last) continue;
      r.last = v;
      s_out->controlChange(s_proj->cfg[t].channel, laneCc(*s_proj, t, l), v);
    }
  }
}

// Grooves: the step whose notes a track is holding, and where its arp is.
struct Player {
  int16_t src;    // step, -1 = nothing held
  int32_t left;   // engine ticks until it lets go, -1 = held until the next chord
  uint32_t age;   // engine ticks since the chord started
  uint32_t hits;  // since the chord started
  uint8_t ch, count, notes[kVoices];  // the last hit, to cut it when the chord changes
};
Player s_player[kTracks];
volatile int8_t s_grooveSlot[kTracks];  // slot of the rhythm last reached, -1 = none

void stopPlayers() {
  for (int t = 0; t < kTracks; ++t) {
    s_player[t] = {-1, -1, 0, 0, 0, 0, {}};
    s_grooveSlot[t] = -1;
  }
}

void cutPlayer(int t) {
  Player &pl = s_player[t];
  for (Pending &p : s_pending) {
    for (int i = 0; p.used && i < pl.count; ++i) {
      if (p.ch != pl.ch || p.note != pl.notes[i]) continue;
      s_out->noteOff(p.ch, p.note);
      p.used = false;
    }
  }
  pl.count = 0;
}

void playSlot(int t, const Groove &g, uint32_t k) {
  Player &pl = s_player[t];
  const int len = groove::slotCount(g);
  s_grooveSlot[t] = int8_t(k % len);
  s_stepCounter++;
  const groove::Slot slot = groove::slotAt(g, k, pl.hits == 0);
  if (slot.kind == groove::Slot::Rest) return;
  uint8_t chord[kVoices], notes[kVoices];
  const int count = stepNotes(*s_proj, s_cur, t, pl.src, chord);  // read now, so edits are heard at once
  if (!count) {
    pl.src = -1;
    return;
  }
  const int n = groove::pick(g, slot, chord, count, pl.hits++, k / len, esp_random(), s_proj->keyRoot % 12, s_proj->scale,
                             notes);
  if (silent(t)) return;
  const uint8_t vel = groove::velocity(s_proj->patterns[s_cur].tracks[t].steps[pl.src].vel, slot.accent);
  int64_t ticks20 = int64_t(groove::slotTicks(g)) * (slot.ties * 20 + groove::gateIndex(g));
  if (pl.left >= 0) ticks20 = std::min<int64_t>(ticks20, int64_t(pl.left) * 20);
  pl.ch = s_proj->cfg[t].channel;
  pl.count = uint8_t(n);
  for (int i = 0; i < n; ++i) trigger(pl.ch, pl.notes[i] = notes[i], vel, ticks20 * s_tickUs / 20);
}

// Once per engine tick, after the track's own step.
void advancePlayer(int t, uint32_t stepTicks, uint32_t swingTicks) {
  Player &pl = s_player[t];
  const Groove &g = s_proj->grooves[s_cur].t[t];
  if (pl.src < 0) return;
  if (pl.left == 0) {
    pl.src = -1;
    s_grooveSlot[t] = -1;
    return;
  }
  const uint32_t ticks = groove::slotTicks(g);
  if (!groove::active(g, s_proj->cfg[t].type)) {
    s_grooveSlot[t] = -1;  // off, but keeping its place: switched on, it joins in at once
  } else if (g.flags & kGrooveRestart) {
    if (pl.age % ticks == 0) playSlot(t, g, pl.age / ticks);
  } else {  // the rhythm runs with the pattern; swing only ever moves a slot later
    const uint32_t k = s_tick / ticks;
    for (uint32_t back = 0; back <= 4 && back <= k; ++back) {
      if (groove::slotStart(g, k - back, stepTicks, swingTicks) != s_tick) continue;
      playSlot(t, g, k - back);
      break;
    }
  }
  pl.age++;
  if (pl.left > 0) pl.left--;
}

void playStep(int t, uint32_t n) {
  const TrackConfig &cfg = s_proj->cfg[t];
  const TrackSeq &tr = s_proj->patterns[s_cur].tracks[t];
  const uint8_t len = (tr.length >= 1 && tr.length <= kSteps) ? tr.length : kPageSteps;
  const int pos = n % len;
  s_pos[t] = pos;
  s_stepCounter++;
  const Step &st = tr.steps[pos];
  s_ratchet[t].left = 0;
  const bool skip = s_skip[t] == int32_t(n);
  s_skip[t] = -1;
  const bool quiet = silent(t);
  if (!quiet) automationStep(t, pos, len, rateTicks(tr.rate));  // before the note it belongs to
  const Groove &gr = s_proj->grooves[s_cur].t[t];
  const bool grooving = groove::active(gr, cfg.type);
  uint8_t notes[kVoices];
  const int count = stepNotes(*s_proj, s_cur, t, pos, notes);
  if (!count || skip) return;
  const int chance = stepChance(st);
  if (chance && int(esp_random() % 100) >= chancePercent(chance)) return;
  // Gate scales with the step length (gate is stored in 1/16-step ticks).
  const uint32_t stepTicks = rateTicks(tr.rate);
  int64_t gateTicks = int64_t(st.gate) * stepTicks / kTicksPer16th;
  cutPlayer(t);
  Player &pl = s_player[t];
  pl.src = int16_t(pos);
  pl.left = (gr.flags & kGrooveNoHold) ? std::max<int32_t>(1, int32_t(gateTicks)) : -1;
  pl.age = pl.hits = 0;
  if (grooving || quiet) return;  // grooving: the step sets the chord and advancePlayer() plays it
  const int hits = stepRepeats(st);
  if (hits > 1) {
    const uint32_t interval = stepTicks / hits;
    gateTicks = std::min<int64_t>(gateTicks, interval * 3 / 4);  // keep the hits separate
    if (gateTicks < 1) gateTicks = 1;
    Ratchet &r = s_ratchet[t];
    r = {uint8_t(hits - 1), cfg.channel, st.vel, uint8_t(count), {}, interval, s_tick + interval, gateTicks * s_tickUs};
    std::copy(notes, notes + count, r.notes);
  }
  for (int i = 0; i < count; ++i) trigger(cfg.channel, notes[i], st.vel, gateTicks * s_tickUs);
}

// At the end of a pattern: song mode moves along the chain; pattern mode
// switches to a queued pattern or loops.
void patternEnd() {
  const int before = s_cur;
  if (s_proj->songMode && s_proj->chainLen > 0) {
    s_chainPos = (s_chainPos + 1) % s_proj->chainLen;
    s_cur = s_proj->chain[s_chainPos] % kPatterns;
  } else if (s_next >= 0) {
    s_cur = s_next;
    s_next = -1;
  }
  s_tick = 0;
  if (s_cur != before) {
    stopRamps();
    stopPlayers();
  }
  for (Ratchet &r : s_ratchet) r.left = 0;
}

void onTick() {
  if (s_tick >= patternTicks(s_proj->patterns[s_cur])) patternEnd();
  advanceRamps();
  // MIDI clock out at 24 PPQN: every 4th engine tick (the count never resets).
  static uint32_t clockTick = 0;
  if (clockTick++ % (kPpqn / 24) == 0 && clockOut()) {
    s_out->realtime(0xF8);
  }
  const uint8_t swing = s_proj->swing < 50 ? 50 : (s_proj->swing > 75 ? 75 : s_proj->swing);
  // Each track steps at its own rate. Swing pushes every odd step later by
  // up to half a step (75%).
  for (int t = 0; t < kTracks; ++t) {
    const uint32_t stepTicks = rateTicks(s_proj->patterns[s_cur].tracks[t].rate);
    const uint32_t n = s_tick / stepTicks;
    const uint32_t phase = s_tick % stepTicks;
    const uint32_t swingTicks = ((uint32_t(swing) - 50) * (2 * stepTicks) + 50) / 100;  // rounded to a tick
    if (phase == ((n & 1) ? swingTicks : 0)) playStep(t, n);
    Ratchet &r = s_ratchet[t];
    if (r.left && s_tick == r.next) {
      for (int i = 0; i < r.count; ++i) trigger(r.ch, r.notes[i], r.vel, r.lenUs);
      r.left--;
      r.next += r.interval;
    }
    advancePlayer(t, stepTicks, swingTicks);
  }
  s_tick++;
}

// Incoming notes, from s_out->poll() on this task.
void onNote(uint8_t ch, uint8_t note, uint8_t vel) {
  const int64_t now = esp_timer_get_time();
  if (!vel) {
    for (Held &h : s_held) {
      if (!h.used || h.ch != ch || h.note != note) continue;
      h.used = false;
      const int64_t gate = (now - h.at) * kTicksPer16th / (int64_t(h.stepTicks) * s_tickUs);
      s_proj->patterns[h.pattern].tracks[h.track].steps[h.step].gate = uint8_t(std::clamp<int64_t>(gate, 1, 96));
      s_recorded = s_recorded + 1;
    }
    return;
  }
  if (!s_rec || !s_playing) return;
  int t = s_recTrack;
  if (s_proj->cfg[t].type == TrackType::Drum && s_proj->cfg[t].note != note) {  // another drum track's sound?
    for (int i = 0; i < kTracks; ++i) {
      if (s_proj->cfg[i].type == TrackType::Drum && s_proj->cfg[i].note == note) {
        t = i;
        break;
      }
    }
  }
  TrackSeq &tr = s_proj->patterns[s_cur].tracks[t];
  const uint32_t stepTicks = rateTicks(tr.rate);
  uint32_t n = (s_tick + stepTicks / 2) / stepTicks;  // nearest step
  if (n * stepTicks >= patternTicks(s_proj->patterns[s_cur])) n = 0;
  const bool ahead = n * stepTicks >= s_tick || (n == 0 && s_tick > stepTicks);
  const int step = n % (tr.length ? tr.length : kPageSteps);
  const bool drum = s_proj->cfg[t].type == TrackType::Drum;
  addNote(*s_proj, s_cur, t, step, drum ? s_proj->cfg[t].note : note);
  tr.steps[step].vel = vel;
  if (ahead) s_skip[t] = int32_t(n);
  for (Held &h : s_held) {
    if (h.used) continue;
    if (!drum) h = {true, ch, note, uint8_t(t), uint8_t(s_cur), uint8_t(step), stepTicks, now};
    break;
  }
  s_recorded = s_recorded + 1;
}

void timerCb(void *) { xTaskNotifyGive(s_task); }

// Incoming realtime messages, from s_out->poll() on this task.
void onRealtime(uint8_t b) {
  if (!external()) return;
  switch (b) {
    case 0xF8: {
      s_clocksSeen++;
      const int64_t now = esp_timer_get_time();
      if (now - s_lastClockUs > 250000) s_clockCount = 0;  // a gap: start measuring again
      s_lastClockUs = now;
      s_clockTimes[s_clockHead] = now;
      s_clockHead = (s_clockHead + 1) % 25;
      if (s_clockCount < 25) s_clockCount++;
      if (s_clockCount >= 7) {  // oldest kept clock to this one
        const int span = s_clockCount - 1;
        const int64_t oldest = s_clockTimes[(s_clockHead + 25 - s_clockCount) % 25];
        s_clockUs = uint32_t((now - oldest) / span);
        s_tickUs = s_clockUs / (kPpqn / 24);  // note lengths follow the incoming tempo
      }
      if (s_playing) s_extTicks += kPpqn / 24;
      break;
    }
    case 0xFA: s_startReq = true; break;  // start from the top
    case 0xFB: s_playing = true; break;   // continue where it stopped
    case 0xFC: s_stopReq = true; break;
  }
}

void task(void *) {
  for (;;) {
    // Wake on each engine tick, or every 1 ms to read MIDI input and release notes.
    uint32_t ticks = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1));
    s_out->poll();

    if (s_startReq) {
      s_startReq = false;
      releaseAll();
      s_tick = 0;
      s_next = -1;
      stopRamps();
      stopPlayers();
      for (Ratchet &r : s_ratchet) r.left = 0;
      for (int32_t &k : s_skip) k = -1;
      if (s_proj->songMode && s_proj->chainLen > 0) {
        s_chainPos = s_startChain % s_proj->chainLen;
        s_cur = s_proj->chain[s_chainPos] % kPatterns;
      } else {
        s_cur = s_startPattern;
      }
      // Programs first, so each track starts on its sound.
      for (int t = 0; t < kTracks; ++t) {
        const TrackConfig &c = s_proj->cfg[t];
        if (c.program != kNoProgram) s_out->programChange(c.channel, c.program);
      }
      if (clockOut()) s_out->realtime(0xFA);
      s_extTicks = 0;  // external: the first clock after Start plays step 1
      s_playing = true;
    }
    if (s_stopReq) {
      s_stopReq = false;
      s_rec = false;
      for (Held &h : s_held) h.used = false;
      if (s_playing) {
        s_playing = false;
        if (clockOut()) s_out->realtime(0xFC);
      }
      releaseAll();
      for (int t = 0; t < kTracks; ++t) {
        s_pos[t] = -1;
      }
      stopPlayers();
      s_stepCounter++;
    }

    Msg m;
    while (xQueueReceive(s_previewQ, &m, 0) == pdTRUE) {
      if (m.kind == 0) trigger(m.ch, m.a, m.b, 200000);
      else if (m.kind == 1) s_out->programChange(m.ch, m.a);
      else s_out->controlChange(m.ch, m.a, m.b);
    }

    if (external()) {  // the timer is ignored; received clocks drive the engine
      ticks = s_extTicks;
      s_extTicks = 0;
    }
    if (s_playing) {
      for (uint32_t i = 0; i < ticks; ++i) {
        onTick();
      }
    }
    releaseDue(esp_timer_get_time());
  }
}

}  // namespace

void begin(MidiOut *out, Project *project) {
  s_out = out;
  s_proj = project;
  for (int t = 0; t < kTracks; ++t) {
    s_pos[t] = -1;
  }
  stopPlayers();
  s_tickUs = periodUs(project->bpm);
  s_previewQ = xQueueCreate(16, sizeof(Msg));
  out->setRealtimeHandler(onRealtime);
  out->setNoteHandler(onNote);
  xTaskCreatePinnedToCore(task, "seq", 4096, nullptr, 10, &s_task, 0);

  const esp_timer_create_args_t args = {.callback = timerCb,
                                        .arg = nullptr,
                                        .dispatch_method = ESP_TIMER_TASK,
                                        .name = "seq_tick",
                                        .skip_unhandled_events = false};
  esp_timer_create(&args, &s_timer);
  esp_timer_start_periodic(s_timer, s_tickUs);
}

void play(int pattern, int chainPos) {
  s_startPattern = constrain(pattern, 0, kPatterns - 1);
  s_startChain = chainPos;
  s_startReq = true;
}
void stop() { s_stopReq = true; }
bool playing() { return s_playing || s_startReq; }

void clockDebug(char *out, int len) {
  int n = snprintf(out, len, "clocks %lu count %d clockUs %lu gaps", (unsigned long)s_clocksSeen, s_clockCount,
                   (unsigned long)s_clockUs);
  for (int k = 1; k < 16 && k < s_clockCount && n < len - 8; ++k) {
    const int64_t a = s_clockTimes[(s_clockHead + 25 - k) % 25], b = s_clockTimes[(s_clockHead + 25 - k - 1) % 25];
    n += snprintf(out + n, len - n, " %ld", long(a - b));
  }
}

uint16_t externalBpm() {
  if (esp_timer_get_time() - s_lastClockUs > 500000 || s_clockCount < 7) return 0;  // no clock coming in
  return uint16_t((60000000ULL + s_clockUs * 12) / (uint64_t(s_clockUs) * 24));
}

void setBpm(uint16_t bpm) {
  if (s_proj->clockExt) return;
  s_tickUs = periodUs(bpm);
  esp_timer_stop(s_timer);
  esp_timer_start_periodic(s_timer, s_tickUs);
}

int8_t position(int track) { return s_pos[track]; }
int8_t grooveSlot(int track) { return s_grooveSlot[track]; }
int currentPattern() { return s_cur; }
int queuedPattern() { return s_next; }
int chainPosition() { return s_chainPos; }
void queuePattern(int pattern) { s_next = (pattern == s_cur) ? -1 : constrain(pattern, 0, kPatterns - 1); }
uint32_t stepCounter() { return s_stepCounter; }
void setSolo(uint16_t mask) { s_solo = mask; }
uint16_t solo() { return s_solo; }
void record(bool on) { s_rec = on; }
bool recording() { return s_rec; }
void setRecordTrack(int track) { s_recTrack = track; }
uint32_t recorded() { return s_recorded; }
uint32_t beat() { return s_tick / kPpqn; }

void preview(uint8_t channel, uint8_t note, uint8_t vel) {
  const Msg m{0, channel, note, vel};
  xQueueSend(s_previewQ, &m, 0);
}

void sendControl(uint8_t channel, uint8_t cc, uint8_t value) {
  const Msg m{2, channel, cc, value};
  xQueueSend(s_previewQ, &m, 0);
}

void sendProgram(uint8_t channel, uint8_t program) {
  const Msg m{1, channel, program, 0};
  xQueueSend(s_previewQ, &m, 0);
}

}  // namespace seq
