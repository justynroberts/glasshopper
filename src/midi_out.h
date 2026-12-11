#pragma once
#include <stdint.h>

// Transport-agnostic MIDI output. The sequencer only talks to this interface;
// USB device mode is the first transport, USB host / BLE / TRS can follow.
struct InjectedTouch {  // test hook: SysEx 07
  int16_t x, y;
  bool down;
  uint32_t t;  // millis() on arrival
};

class MidiOut {
 public:
  virtual ~MidiOut() = default;
  virtual void begin() = 0;
  virtual bool connected() const = 0;
  virtual const char *name() const = 0;
  // Send one channel-voice or system message. len is 1..3.
  virtual void send(const uint8_t *msg, uint8_t len) = 0;
  // Service incoming data. Called from the sequencer task, so incoming clock
  // is handled without waiting for the UI.
  virtual void poll() {}
  // Called from poll() for each incoming realtime byte (F8 clock, FA start,
  // FB continue, FC stop).
  void setRealtimeHandler(void (*fn)(uint8_t)) { realtimeHandler_ = fn; }
  // Called from poll() for each incoming note; velocity 0 = note off.
  void setNoteHandler(void (*fn)(uint8_t ch, uint8_t note, uint8_t vel)) { noteHandler_ = fn; }
  // True once after the host asked for a screenshot (SysEx command 02).
  virtual bool takeScreenshotRequest() { return false; }
  // Pending UI test command (SysEx 04 <mode> <track>), or false.
  virtual bool takeUiCommand(uint8_t &mode, uint8_t &track) { return false; }
  // Pending injected touch (SysEx 07 <x lo> <x hi> <y lo> <y hi> <down>), or false.
  virtual bool takeTouch(InjectedTouch &out) { return false; }
  // Pending animation freeze (SysEx 08 <percent>; over 100 = run normally), or false.
  virtual bool takeFreeze(uint8_t &percent) { return false; }
  // True once after the host asked for the MIDI-in report (SysEx 05).
  virtual bool takeDebugRequest() { return false; }
  // Send printable ASCII as F0 7D 'C' 'Y' 'D' 06 <text> F7.
  virtual void sendText(const char *text) {}
  // Stream the landscape screen as SysEx, one message per column.
  virtual void sendScreenshot(const uint16_t *fb, int w, int h) {}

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
  void programChange(uint8_t ch, uint8_t program) {
    const uint8_t m[2] = {uint8_t(0xC0 | ((ch - 1) & 0x0F)), uint8_t(program & 0x7F)};
    send(m, 2);
  }
  void realtime(uint8_t status) { send(&status, 1); }  // 0xF8 clock, 0xFA start, 0xFC stop

 protected:
  void (*realtimeHandler_)(uint8_t) = nullptr;
  void (*noteHandler_)(uint8_t, uint8_t, uint8_t) = nullptr;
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
  bool takeScreenshotRequest() override;
  bool takeUiCommand(uint8_t &mode, uint8_t &track) override;
  void sendScreenshot(const uint16_t *fb, int w, int h) override;
  bool takeDebugRequest() override;
  bool takeTouch(InjectedTouch &out) override;
  bool takeFreeze(uint8_t &percent) override;
  void sendText(const char *text) override;
  uint32_t debugAt = 0;            // when the last report request arrived
  uint32_t cinCount[16] = {};      // incoming packets by code index number
  uint32_t realtimeCount[8] = {};  // incoming F8..FF bytes, any packet type

 private:
  volatile bool debugRequested_ = false;
  volatile bool freeze_ = false;
  volatile uint8_t freezePercent_ = 127;
  static constexpr uint32_t kTouches = 32;  // filled by the sequencer task, emptied by the UI loop
  InjectedTouch touches_[kTouches];
  volatile uint32_t touchIn_ = 0, touchOut_ = 0;
  Stats stats_{0, 0};
  volatile bool screenshotRequested_ = false;
  volatile bool uiCmd_ = false;
  volatile uint8_t uiMode_ = 0, uiTrack_ = 0;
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

// Host commands, SysEx F0 7D 'C' 'Y' 'D' <cmd> F7 (0x7D = non-commercial ID):
//   01  reboot into the ROM bootloader, so it can be flashed without BOOT
//   02  screenshot: replies with one F0 7D 'C' 'Y' 'D' 03 <x lo> <x hi> <pixels> F7
//       per screen column, each RGB565 pixel as 3 bytes of 7 bits (low first)
//   07 <x lo> <x hi> <y lo> <y hi> <down>  inject a touch (7-bit halves), for tests
//   05  MIDI-in report: replies F0 7D 'C' 'Y' 'D' 06 <ASCII text> F7
//   04 <view> <track>  switch the UI (see ui::show) and track, for automated
//       screenshots
void enterBootloader();
