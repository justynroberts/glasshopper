// MIT License - Copyright (c) fintonlabs.com
#pragma once
#include <stddef.h>
#include <stdint.h>

// Compact storage for projects. Most steps repeat the same four bytes, so each
// byte is XORed with the one four back and the resulting runs of zeros are
// counted. A typical 147 KB project packs to a few KB, which keeps the flash
// write (it stalls both cores) short.
namespace codec {

size_t packBound(size_t n);  // output space that is always enough
size_t pack(const uint8_t *in, size_t n, uint8_t *out, size_t cap);  // packed size, or 0 if it didn't fit
bool unpack(const uint8_t *in, size_t n, uint8_t *out, size_t size);  // true only when exactly `size` bytes came out
uint32_t crc32(const uint8_t *data, size_t n);

}  // namespace codec
