#include "storage.h"

#include <Arduino.h>
#include <Preferences.h>

namespace storage {
namespace {

// Bump when the Pattern layout changes; older blobs are then ignored.
constexpr uint32_t kFormat = 0x43594402;  // "CYD" v2: 16 tracks, programs
constexpr uint32_t kSaveDelayMs = 2000;

uint32_t s_changedAt = 0;
bool s_pending = false;

}  // namespace

bool load(Pattern &p) {
  Preferences prefs;
  if (!prefs.begin("cydsynth", true)) {
    return false;
  }
  bool ok = false;
  if (prefs.getUInt("fmt", 0) == kFormat && prefs.getBytesLength("pat") == sizeof(Pattern)) {
    ok = prefs.getBytes("pat", &p, sizeof(Pattern)) == sizeof(Pattern);
  }
  prefs.end();
  return ok;
}

void markChanged() {
  s_pending = true;
  s_changedAt = millis();
}

void service(const Pattern &p) {
  if (!s_pending || millis() - s_changedAt < kSaveDelayMs) {
    return;
  }
  s_pending = false;
  Preferences prefs;
  if (prefs.begin("cydsynth", false)) {
    prefs.putUInt("fmt", kFormat);
    prefs.putBytes("pat", &p, sizeof(Pattern));
    prefs.end();
  }
}

}  // namespace storage
