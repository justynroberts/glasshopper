// MIT License - Copyright (c) fintonlabs.com
#include "project_file.h"

#include <Arduino.h>

#include "codec.h"

namespace project_file {
namespace {

constexpr uint32_t kMagic = 0x35445943;      // "CYD5"
constexpr uint32_t kOldFlash = 0x43594404;   // v4 in internal flash: this word, size, Project
constexpr uint32_t kOldCard = 0x53445943;    // v4 on the card: "CYDS", a version byte, size, Project

struct Header {
  uint32_t magic, revision, device, size, packed, crc;
};

}  // namespace

uint32_t deviceId() { return uint32_t(ESP.getEfuseMac() >> 16); }

bool write(fs::File &f, const Project &p, uint32_t revision) {
  const size_t cap = codec::packBound(sizeof(Project));
  uint8_t *buf = static_cast<uint8_t *>(ps_malloc(cap));
  if (!buf) return false;
  const size_t n = codec::pack(reinterpret_cast<const uint8_t *>(&p), sizeof(Project), buf, cap);
  const Header h{kMagic, revision, deviceId(), uint32_t(sizeof(Project)), uint32_t(n), codec::crc32(buf, n)};
  const bool ok = n && f.write(reinterpret_cast<const uint8_t *>(&h), sizeof(h)) == sizeof(h) && f.write(buf, n) == n;
  free(buf);
  return ok;
}

bool read(fs::File &f, Project &p, uint32_t *revision, uint32_t *device) {
  if (revision) *revision = 0;
  if (device) *device = 0;
  Header h{};
  if (f.read(reinterpret_cast<uint8_t *>(&h.magic), 4) != 4) return false;
  Project *tmp = static_cast<Project *>(ps_calloc(1, sizeof(Project)));  // zeroed: fields the file lacks
  if (!tmp) return false;
  bool ok = false;
  if (h.magic == kMagic) {
    uint8_t *buf = nullptr;
    if (f.read(reinterpret_cast<uint8_t *>(&h) + 4, sizeof(h) - 4) == sizeof(h) - 4 && h.size >= kProjectMinSize &&
        h.size <= sizeof(Project) && h.packed <= codec::packBound(sizeof(Project)) &&
        (buf = static_cast<uint8_t *>(ps_malloc(h.packed)))) {
      ok = f.read(buf, h.packed) == h.packed && codec::crc32(buf, h.packed) == h.crc &&
           codec::unpack(buf, h.packed, reinterpret_cast<uint8_t *>(tmp), h.size);
    }
    free(buf);
    if (ok && revision) *revision = h.revision;
    if (ok && device) *device = h.device;
  } else if (h.magic == kOldFlash || h.magic == kOldCard) {
    uint8_t version = 4;
    uint32_t size = 0;
    ok = (h.magic == kOldFlash || (f.read(&version, 1) == 1 && version == 4)) &&
         f.read(reinterpret_cast<uint8_t *>(&size), 4) == 4 && size >= kProjectMinSize && size <= sizeof(Project) &&
         f.read(reinterpret_cast<uint8_t *>(tmp), size) == size;
  }
  if (ok) memcpy(&p, tmp, sizeof(Project));
  free(tmp);
  return ok;
}

}  // namespace project_file
