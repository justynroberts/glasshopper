#include "storage.h"

#include <Arduino.h>
#include <LittleFS.h>

namespace storage {
namespace {

// Bump when the Project layout changes; older files are then ignored.
constexpr uint32_t kFormat = 0x43594404;  // "CYD" v4: 16 patterns and a chain
constexpr uint32_t kSaveDelayMs = 2000;
const char *kPath = "/project.cyd";

uint32_t s_changedAt = 0;
bool s_pending = false;
bool s_fs = false;

bool mount() {
  if (!s_fs) s_fs = LittleFS.begin(true);  // formats the partition on first use
  return s_fs;
}

}  // namespace

bool load(Project &p) {
  if (!mount()) return false;
  File f = LittleFS.open(kPath, "r");
  if (!f) return false;
  uint32_t fmt = 0, size = 0;
  Project *tmp = static_cast<Project *>(ps_calloc(1, sizeof(Project)));  // PSRAM scratch copy, zeroed
  const bool ok = tmp && f.read(reinterpret_cast<uint8_t *>(&fmt), 4) == 4 && fmt == kFormat &&
                  f.read(reinterpret_cast<uint8_t *>(&size), 4) == 4 && size >= kProjectMinSize &&
                  size <= sizeof(Project) &&
                  f.read(reinterpret_cast<uint8_t *>(tmp), size) == size;
  f.close();
  if (ok) memcpy(&p, tmp, sizeof(Project));
  free(tmp);
  return ok;
}

void markChanged() {
  s_pending = true;
  s_changedAt = millis();
}

void service(const Project &p, bool playing) {
  if (!s_pending || playing || millis() - s_changedAt < kSaveDelayMs) return;
  s_pending = false;
  if (!mount()) return;
  File f = LittleFS.open(kPath, "w");
  if (!f) return;
  const uint32_t fmt = kFormat, size = sizeof(Project);
  f.write(reinterpret_cast<const uint8_t *>(&fmt), 4);
  f.write(reinterpret_cast<const uint8_t *>(&size), 4);
  f.write(reinterpret_cast<const uint8_t *>(&p), size);
  f.close();
}

}  // namespace storage
