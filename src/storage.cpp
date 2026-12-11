#include "storage.h"

#include <Arduino.h>
#include <LittleFS.h>

#include "project_file.h"
#include "sdcard.h"

namespace storage {
namespace {

constexpr uint32_t kSaveDelayMs = 2000;
constexpr uint32_t kCardDelayMs = 3000;   // playing: after the last edit...
constexpr uint32_t kCardMaxMs = 15000;    // ...but at least this often while edits keep coming
constexpr uint32_t kCardRetryMs = 10000;  // between attempts
const char *kPath = "/project.cyd";

bool s_fs = false;
uint32_t s_revision = 0;   // of the newest saved copy
bool s_pending = false;    // not in flash yet
bool s_unsaved = false;    // not saved anywhere yet
uint32_t s_changedAt = 0, s_firstAt = 0, s_triedAt = 0;

TaskHandle_t s_task = nullptr;
Project *s_copy = nullptr;          // what the task is writing
volatile uint32_t s_copyRevision = 0;
volatile int s_result = 0;          // 0 idle, 1 writing, 2 saved, 3 failed

bool mount() {
  if (!s_fs) s_fs = LittleFS.begin(true);  // formats the partition on first use
  return s_fs;
}

void cardTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    s_result = sdcard::saveAuto(s_copyRevision & 1, *s_copy, s_copyRevision) ? 2 : 3;
  }
}

void startCardSave(const Project &p, uint32_t now) {
  if (s_result != 0 || !sdcard::mounted()) return;
  s_triedAt = now;
  if (!s_copy) s_copy = static_cast<Project *>(ps_malloc(sizeof(Project)));
  if (!s_copy) return;
  if (!s_task) xTaskCreatePinnedToCore(cardTask, "autosave", 6144, nullptr, 1, &s_task, 1);
  memcpy(s_copy, &p, sizeof(Project));
  s_copyRevision = ++s_revision;
  s_unsaved = false;  // edits from here on set it again
  s_firstAt = 0;
  s_result = 1;
  xTaskNotifyGive(s_task);
}

}  // namespace

bool load(Project &p) {
  bool found = false;
  if (mount()) {
    File f = LittleFS.open(kPath, "r");
    if (f) {
      found = project_file::read(f, p, &s_revision);
      f.close();
    }
  }
  // A newer copy on the card means the power went while playing.
  if (sdcard::refresh()) {
    for (int i = 0; i < 2; ++i) {
      uint32_t revision = 0;
      if (sdcard::loadAuto(i, p, found ? s_revision : 0, &revision)) {
        s_revision = revision;
        found = true;
        markChanged();  // bring flash up to date
      }
    }
  }
  return found;
}

void markChanged() {
  s_changedAt = millis();
  if (!s_unsaved) s_firstAt = s_changedAt;
  s_pending = true;
  s_unsaved = true;
}

bool unsaved() { return s_unsaved; }

void service(const Project &p, bool playing) {
  const uint32_t now = millis();
  if (s_result >= 2) {
    if (s_result == 3) {  // card gone or full: still only in memory
      s_unsaved = true;
      if (!s_firstAt) s_firstAt = now;
    }
    s_result = 0;
  }
  if (!s_pending) return;
  if (playing) {
    if (!s_unsaved || now - s_triedAt < kCardRetryMs) return;
    if (now - s_changedAt >= kCardDelayMs || now - s_firstAt >= kCardMaxMs) startCardSave(p, now);
    return;
  }
  if (now - s_changedAt < kSaveDelayMs) return;
  s_pending = false;
  if (!mount()) return;
  File f = LittleFS.open(kPath, "w");  // the old copy stays valid until close()
  if (!f) return;
  const bool ok = project_file::write(f, p, ++s_revision);
  f.close();
  if (ok) s_unsaved = false;
}

}  // namespace storage
