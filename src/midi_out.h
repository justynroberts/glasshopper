#pragma once
#include <stdint.h>

// Transport-agnostic MIDI output. The sequencer only talks to this interface;
// USB device mode is the first transport, USB host / BLE / TRS can follow.
class MidiOut {
 public:
  virtual ~MidiOut() = default;
  virtual void begin() = 0;
  virtual bool connected() const = 0;
  virtual const char *name() const = 0;
  // Send one channel-voice or system message. len is 1..3.
  virtual void send(const uint8_t *msg, uint8_t len) = 0;
  // Service incoming data; call from the main loop.
  virtual void poll() {}

  struct Stats {
    uint32_t sent;
    uint32_t dropped;  // transport refused the message (buffer full / host not reading)
  };
  virtual Stats stats() const { return {0, 0}; }

  // channel is 1..16
  void noteOn(uint8_t ch, uint8_t note, uint8_t vel) {
    const uint8_t m[3] = {uint8_t(0x90 | ((ch - 1) & 0x0F)), uint8_t(note & 0x7F), uint8_t(vel & 0x7F)};
    send(m, 3);
  }
  void noteOff(uint8_t ch, uint8_t note) {
    const uint8_t m[3] = {uint8_t(0x80 | ((ch - 1) & 0x0F)), uint8_t(note & 0x7F), 0};
    send(m, 3);
  }
  void controlChange(uint8_t ch, uint8_t cc, uint8_t val) {
    const uint8_t m[3] = {uint8_t(0xB0 | ((ch - 1) & 0x0F)), uint8_t(cc & 0x7F), uint8_t(val & 0x7F)};
    send(m, 3);
  }
  void realtime(uint8_t status) { send(&status, 1); }  // 0xF8 clock, 0xFA start, 0xFC stop
};

// Class-compliant USB MIDI device over the S3's native USB (TinyUSB).
class UsbMidiOut : public MidiOut {
 public:
  void begin() override;
  bool connected() const override;
  const char *name() const override { return "USB"; }
  void send(const uint8_t *msg, uint8_t len) override;
  void poll() override;
  Stats stats() const override { return stats_; }

 private:
  Stats stats_{0, 0};
  uint8_t sysex_[16];
  uint8_t sysexLen_ = 0;
  void onSysexByte(uint8_t b);
};

// Logs to Serial instead of sending; used by the diag build (USB-Serial/JTAG mode).
class NullMidiOut : public MidiOut {
 public:
  void begin() override {}
  bool connected() const override { return false; }
  const char *name() const override { return "none"; }
  void send(const uint8_t *msg, uint8_t len) override;
  Stats stats() const override { return stats_; }

 private:
  Stats stats_{0, 0};
};

// SysEx that makes the firmware reboot into the ROM bootloader, so it can be
// flashed without the BOOT button: F0 7D 'C' 'Y' 'D' 01 F7 (0x7D = non-commercial ID).
void enterBootloader();
