#include "sdcard.h"

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>

#include "board.h"
#include "project_file.h"

namespace sdcard {
namespace {

SPIClass s_spi(HSPI);
bool s_mounted = false;
uint16_t s_used = 0;

// The card is used by the UI and by the autosave task.
SemaphoreHandle_t s_mutex = xSemaphoreCreateRecursiveMutex();
struct Lock {
  Lock() { xSemaphoreTakeRecursive(s_mutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGiveRecursive(s_mutex); }
};

void path(int slot, char *out, size_t len) { snprintf(out, len, "/cydsynth/p%02d.cyd", slot + 1); }

}  // namespace

bool refresh() {
  Lock lock;
  if (s_mounted && SD.cardType() == CARD_NONE) {
    SD.end();
    s_mounted = false;
  }
  if (!s_mounted) {
    s_spi.begin(board::SD_SCK, board::SD_MISO, board::SD_MOSI, board::SD_CS);
    s_mounted = SD.begin(board::SD_CS, s_spi, 20000000, "/sd", 4);
    if (s_mounted && !SD.exists("/cydsynth")) SD.mkdir("/cydsynth");
  }
  s_used = 0;
  if (s_mounted) {
    char p[24];
    for (int i = 0; i < kSlots; ++i) {
      path(i, p, sizeof(p));
      if (SD.exists(p)) s_used |= (1u << i);
    }
  }
  return s_mounted;
}

bool mounted() { return s_mounted; }
bool slotUsed(int slot) { return s_used & (1u << slot); }

static bool writeFile(const char *name, const Project &p, uint32_t revision) {
  File f = SD.open(name, FILE_WRITE);
  if (!f) return false;
  const bool ok = project_file::write(f, p, revision);
  f.close();
  return ok;
}

bool save(int slot, const Project &p) {
  Lock lock;
  if (!s_mounted) return false;
  char name[24];
  path(slot, name, sizeof(name));
  const bool ok = writeFile(name, p, 0);
  if (ok) s_used |= (1u << slot);
  return ok;
}

bool load(int slot, Project &p) {
  Lock lock;
  if (!s_mounted) return false;
  char name[24];
  path(slot, name, sizeof(name));
  File f = SD.open(name, FILE_READ);
  if (!f) return false;
  const bool ok = project_file::read(f, p);
  f.close();
  return ok;
}

bool saveAuto(int which, const Project &p, uint32_t revision) {
  Lock lock;
  return s_mounted && writeFile(which ? "/cydsynth/auto1.cyd" : "/cydsynth/auto0.cyd", p, revision);
}

bool loadAuto(int which, Project &p, uint32_t newerThan, uint32_t *revision) {
  Lock lock;
  if (!s_mounted) return false;
  const char *name = which ? "/cydsynth/auto1.cyd" : "/cydsynth/auto0.cyd";
  if (!SD.exists(name)) return false;
  File f = SD.open(name, FILE_READ);
  if (!f) return false;
  Project *tmp = static_cast<Project *>(ps_malloc(sizeof(Project)));
  uint32_t device = 0;
  const bool ok = tmp && project_file::read(f, *tmp, revision, &device) && device == project_file::deviceId() &&
                  *revision > newerThan;
  f.close();
  if (ok) memcpy(&p, tmp, sizeof(Project));
  free(tmp);
  return ok;
}

}  // namespace sdcard
