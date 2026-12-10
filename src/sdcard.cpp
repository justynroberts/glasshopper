#include "sdcard.h"

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>

#include "board.h"

namespace sdcard {
namespace {

// File layout: "CYDS", format version, Project size (LE32), then the Project.
constexpr uint8_t kMagic[4] = {'C', 'Y', 'D', 'S'};
constexpr uint8_t kVersion = 4;

SPIClass s_spi(HSPI);
bool s_mounted = false;
uint16_t s_used = 0;

void path(int slot, char *out, size_t len) { snprintf(out, len, "/cydsynth/p%02d.cyd", slot + 1); }

}  // namespace

bool refresh() {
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

bool save(int slot, const Project &p) {
  if (!s_mounted) return false;
  char name[24];
  path(slot, name, sizeof(name));
  File f = SD.open(name, FILE_WRITE);
  if (!f) return false;
  const uint32_t size = sizeof(Project);
  bool ok = f.write(kMagic, 4) == 4 && f.write(kVersion) == 1 &&
            f.write(reinterpret_cast<const uint8_t *>(&size), 4) == 4 &&
            f.write(reinterpret_cast<const uint8_t *>(&p), size) == size;
  f.close();
  if (ok) s_used |= (1u << slot);
  return ok;
}

bool load(int slot, Project &p) {
  if (!s_mounted) return false;
  char name[24];
  path(slot, name, sizeof(name));
  File f = SD.open(name, FILE_READ);
  if (!f) return false;
  uint8_t magic[4];
  uint8_t version = 0;
  uint32_t size = 0;
  Project *tmp = static_cast<Project *>(ps_calloc(1, sizeof(Project)));  // PSRAM scratch copy, zeroed
  if (!tmp) {
    f.close();
    return false;
  }
  bool ok = f.read(magic, 4) == 4 && memcmp(magic, kMagic, 4) == 0 && f.read(&version, 1) == 1 &&
            version == kVersion && f.read(reinterpret_cast<uint8_t *>(&size), 4) == 4 &&
            size >= kProjectMinSize && size <= sizeof(Project) && f.read(reinterpret_cast<uint8_t *>(tmp), size) == size;
  f.close();
  if (ok) memcpy(&p, tmp, sizeof(Project));
  free(tmp);
  return ok;
}

}  // namespace sdcard
