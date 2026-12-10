#include "sequencer.h"

#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

namespace seq {
namespace {

MidiOut *s_out = nullptr;
Pattern *s_pat = nullptr;

TaskHandle_t s_task = nullptr;
esp_timer_handle_t s_timer = nullptr;
QueueHandle_t s_previewQ = nullptr;

volatile bool s_playing = false;
volatile bool s_startReq = false;
volatile bool s_stopReq = false;
volatile uint32_t s_tickUs = 5208;  // 120 BPM
volatile int8_t s_pos[kTracks];
volatile uint32_t s_stepCounter = 0;

uint32_t s_tick = 0;  // engine ticks since start

struct Pending {
  bool used;
  uint8_t ch;
  uint8_t note;
  int64_t offAtUs;
};
Pending s_pending[64];

struct Msg {
  uint8_t kind;  // 0 preview note, 1 program change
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

void playStep(uint32_t sixteenth) {
  for (int t = 0; t < kTracks; ++t) {
    const Track &tr = s_pat->tracks[t];
    const uint8_t len = (tr.length >= 1 && tr.length <= kSteps) ? tr.length : kSteps;
    const int pos = sixteenth % len;
    s_pos[t] = pos;
    const Step &st = tr.steps[pos];
    if (!st.on || tr.muted) {
      continue;
    }
    trigger(tr.channel, st.note, st.vel, int64_t(st.gate) * s_tickUs);
  }
  s_stepCounter++;
}

void onTick() {
  // MIDI clock runs at 24 PPQN: every 4th engine tick.
  if (s_tick % (kPpqn / 24) == 0) {
    s_out->realtime(0xF8);
  }
  // Swing pushes every odd 16th later by up to half a 16th (75%).
  const uint32_t sixteenth = s_tick / kTicksPer16th;
  const uint32_t phase = s_tick % kTicksPer16th;
  const uint8_t swing = s_pat->swing < 50 ? 50 : (s_pat->swing > 75 ? 75 : s_pat->swing);
  const uint32_t swingTicks = (uint32_t(swing) - 50) * (2 * kTicksPer16th) / 100;
  const uint32_t due = (sixteenth & 1) ? swingTicks : 0;
  if (phase == due) {
    playStep(sixteenth);
  }
  s_tick++;
}

void timerCb(void *) { xTaskNotifyGive(s_task); }

void task(void *) {
  for (;;) {
    // Wake on each engine tick, or every 5 ms to release preview notes while stopped.
    const uint32_t ticks = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5));

    if (s_startReq) {
      s_startReq = false;
      releaseAll();
      s_tick = 0;
      // Programs first, so each track starts on its sound.
      for (int t = 0; t < kTracks; ++t) {
        const Track &tr = s_pat->tracks[t];
        if (tr.program != kNoProgram) s_out->programChange(tr.channel, tr.program);
      }
      s_out->realtime(0xFA);
      s_playing = true;
    }
    if (s_stopReq) {
      s_stopReq = false;
      if (s_playing) {
        s_playing = false;
        s_out->realtime(0xFC);
      }
      releaseAll();
      for (int t = 0; t < kTracks; ++t) {
        s_pos[t] = -1;
      }
      s_stepCounter++;
    }

    Msg m;
    while (xQueueReceive(s_previewQ, &m, 0) == pdTRUE) {
      if (m.kind == 0) trigger(m.ch, m.a, m.b, 200000);
      else s_out->programChange(m.ch, m.a);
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

void begin(MidiOut *out, Pattern *pattern) {
  s_out = out;
  s_pat = pattern;
  for (int t = 0; t < kTracks; ++t) {
    s_pos[t] = -1;
  }
  s_tickUs = periodUs(pattern->bpm);
  s_previewQ = xQueueCreate(16, sizeof(Msg));
  xTaskCreatePinnedToCore(task, "seq", 4096, nullptr, 10, &s_task, 0);

  const esp_timer_create_args_t args = {.callback = timerCb,
                                        .arg = nullptr,
                                        .dispatch_method = ESP_TIMER_TASK,
                                        .name = "seq_tick",
                                        .skip_unhandled_events = false};
  esp_timer_create(&args, &s_timer);
  esp_timer_start_periodic(s_timer, s_tickUs);
}

void play() { s_startReq = true; }
void stop() { s_stopReq = true; }
bool playing() { return s_playing || s_startReq; }

void setBpm(uint16_t bpm) {
  s_tickUs = periodUs(bpm);
  esp_timer_stop(s_timer);
  esp_timer_start_periodic(s_timer, s_tickUs);
}

int8_t position(int track) { return s_pos[track]; }
uint32_t stepCounter() { return s_stepCounter; }

void preview(uint8_t channel, uint8_t note, uint8_t vel) {
  const Msg m{0, channel, note, vel};
  xQueueSend(s_previewQ, &m, 0);
}

void sendProgram(uint8_t channel, uint8_t program) {
  const Msg m{1, channel, program, 0};
  xQueueSend(s_previewQ, &m, 0);
}

}  // namespace seq
