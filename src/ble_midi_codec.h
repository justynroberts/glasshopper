// MIT License - Copyright (c) fintonlabs.com
#pragma once
#include <stdint.h>
#include <string.h>

// The BLE MIDI packet format: one header byte with the top six bits of a 13-bit
// millisecond timestamp, then each message behind a byte with the low seven.
namespace ble_midi {

class Packer {
 public:
  explicit Packer(int limit) : limit_(limit > int(sizeof(buf_)) ? int(sizeof(buf_)) : (limit < 20 ? 20 : limit)) {}
  // False if the message needs a new packet: no room, or a different header.
  bool add(const uint8_t *msg, uint8_t len, uint16_t ms) {
    const uint8_t header = uint8_t(0x80 | ((ms >> 7) & 0x3F));
    if (n_ && (buf_[0] != header || n_ + 1 + len > limit_)) return false;
    if (!n_) buf_[n_++] = header;
    buf_[n_++] = uint8_t(0x80 | (ms & 0x7F));
    memcpy(buf_ + n_, msg, len);
    n_ += len;
    messages_++;
    return true;
  }
  void clear() { n_ = messages_ = 0; }
  const uint8_t *data() const { return buf_; }
  int size() const { return n_; }
  int messages() const { return messages_; }

 private:
  uint8_t buf_[128];
  int limit_, n_ = 0, messages_ = 0;
};

inline int dataBytes(uint8_t status) {
  switch (status & 0xF0) {
    case 0xC0: case 0xD0: return 1;
    case 0xF0: return -1;  // system messages: only realtime is handled
    default: return 2;
  }
}

// Calls fn(message, length) for each channel and realtime message. Handles
// running status, with or without timestamps in between; skips SysEx.
template <typename F>
void parse(const uint8_t *d, int len, F fn) {
  if (len < 3 || !(d[0] & 0x80)) return;
  uint8_t running = 0;
  bool sysex = false;
  for (int i = 1; i < len;) {
    if (d[i] & 0x80) {  // a timestamp, then a status byte or running-status data
      if (++i >= len) return;
      if (d[i] & 0x80) {
        const uint8_t status = d[i++];
        if (status >= 0xF8) {
          fn(&status, uint8_t(1));
          continue;
        }
        sysex = status == 0xF0;
        running = dataBytes(status) > 0 ? status : 0;
      }
    }
    if (sysex || !running) {
      if (i < len && !(d[i] & 0x80)) ++i;
      continue;
    }
    const int n = dataBytes(running);
    if (i + n > len) return;
    uint8_t m[3] = {running, 0, 0};
    for (int k = 0; k < n; ++k) {
      if (d[i + k] & 0x80) return;  // malformed
      m[1 + k] = d[i + k];
    }
    i += n;
    fn(m, uint8_t(1 + n));
  }
}

}  // namespace ble_midi
