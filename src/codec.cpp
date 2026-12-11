// MIT License - Copyright (c) fintonlabs.com
#include "codec.h"

#include <string.h>

// Tokens: 0..127 = that many + 1 literal bytes follow; 128..254 = a run of
// (token - 127) zeros; 255 = a run whose length is the next two bytes (LE).
namespace codec {

size_t packBound(size_t n) { return n + n / 128 + 16; }

static inline uint8_t delta(const uint8_t *in, size_t i) { return i < 4 ? in[i] : uint8_t(in[i] ^ in[i - 4]); }

size_t pack(const uint8_t *in, size_t n, uint8_t *out, size_t cap) {
  size_t i = 0, o = 0;
  while (i < n) {
    size_t run = 0;
    while (i + run < n && run < 65535 && delta(in, i + run) == 0) ++run;
    if (run) {
      if (run <= 127) {
        if (o + 1 > cap) return 0;
        out[o++] = uint8_t(127 + run);
      } else {
        if (o + 3 > cap) return 0;
        out[o++] = 255;
        out[o++] = uint8_t(run);
        out[o++] = uint8_t(run >> 8);
      }
      i += run;
      continue;
    }
    size_t len = 1;  // literals, up to the next pair of zeros
    while (i + len < n && len < 128 && !(delta(in, i + len) == 0 && (i + len + 1 >= n || delta(in, i + len + 1) == 0))) ++len;
    if (o + 1 + len > cap) return 0;
    out[o++] = uint8_t(len - 1);
    for (size_t k = 0; k < len; ++k) out[o++] = delta(in, i + k);
    i += len;
  }
  return o;
}

bool unpack(const uint8_t *in, size_t n, uint8_t *out, size_t size) {
  size_t i = 0, o = 0;
  while (i < n) {
    const uint8_t c = in[i++];
    size_t len;
    bool literal = false;
    if (c < 128) {
      len = size_t(c) + 1;
      literal = true;
      if (i + len > n) return false;
    } else if (c < 255) {
      len = c - 127;
    } else {
      if (i + 2 > n) return false;
      len = in[i] | (size_t(in[i + 1]) << 8);
      i += 2;
    }
    if (o + len > size) return false;
    for (size_t k = 0; k < len; ++k, ++o) {
      const uint8_t d = literal ? in[i++] : 0;
      out[o] = o < 4 ? d : uint8_t(d ^ out[o - 4]);
    }
  }
  return o == size;
}

uint32_t crc32(const uint8_t *data, size_t n) {
  uint32_t crc = 0xFFFFFFFF;
  for (size_t i = 0; i < n; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
  }
  return ~crc;
}

}  // namespace codec
