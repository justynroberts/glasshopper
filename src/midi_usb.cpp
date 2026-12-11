#include <Arduino.h>

#ifndef MIDI_NULL

#include "USB.h"
#include "USBMIDI.h"
#include "esp32-hal-tinyusb.h"
#include "midi_out.h"

#if ARDUINO_USB_MODE
#error "USB MIDI needs ARDUINO_USB_MODE=0 (OTG / TinyUSB)"
#endif

static USBMIDI s_midi;
// Serialises writers (sequencer task, screenshot) so a SysEx message is never
// split by a note message: hosts treat that as a corrupted SysEx.
static SemaphoreHandle_t s_lock = nullptr;

static const uint8_t kSysexHeader[] = {0xF0, 0x7D, 'C', 'Y', 'D'};

void enterBootloader() { usb_persist_restart(RESTART_BOOTLOADER); }

void UsbMidiOut::begin() {
  // Product/manufacturer names come from USB_PRODUCT / USB_MANUFACTURER in
  // platformio.ini.
  s_lock = xSemaphoreCreateMutex();
  s_midi.begin();
  USB.begin();
}

bool UsbMidiOut::connected() const { return (bool)USB; }

void UsbMidiOut::send(const uint8_t *msg, uint8_t len) {
  if (len == 0) {
    return;
  }
  // USB-MIDI event packet: cable 0, code index number = status high nibble
  // for channel messages; 0x0F (single byte) for realtime.
  midiEventPacket_t pkt{};
  const uint8_t status = msg[0];
  pkt.header = (status >= 0xF8) ? 0x0F : (status >> 4);
  pkt.byte1 = status;
  pkt.byte2 = len > 1 ? msg[1] : 0;
  pkt.byte3 = len > 2 ? msg[2] : 0;
  xSemaphoreTake(s_lock, portMAX_DELAY);
  const bool ok = s_midi.writePacket(&pkt);
  xSemaphoreGive(s_lock);
  if (ok) {
    stats_.sent++;
  } else {
    stats_.dropped++;
  }
}

void UsbMidiOut::onSysexByte(uint8_t b) {
  if (b == 0xF0) {
    sysexLen_ = 0;
  }
  if (sysexLen_ < sizeof(sysex_)) {
    sysex_[sysexLen_++] = b;
  }
  if (b == 0xF7) {
    if (sysexLen_ == sizeof(kSysexHeader) + 4 && memcmp(sysex_, kSysexHeader, sizeof(kSysexHeader)) == 0 &&
        sysex_[sizeof(kSysexHeader)] == 0x04) {
      uiMode_ = sysex_[sizeof(kSysexHeader) + 1];
      uiTrack_ = sysex_[sizeof(kSysexHeader) + 2];
      uiCmd_ = true;
    }
    if (sysexLen_ == sizeof(kSysexHeader) + 7 && memcmp(sysex_, kSysexHeader, sizeof(kSysexHeader)) == 0 &&
        sysex_[sizeof(kSysexHeader)] == 0x07) {
      const uint8_t *d = sysex_ + sizeof(kSysexHeader) + 1;
      InjectedTouch &q = touches_[touchIn_ % kTouches];
      q.x = int16_t(d[0] | (d[1] << 7));
      q.y = int16_t(d[2] | (d[3] << 7));
      q.down = d[4];
      q.t = millis();
      touchIn_ = touchIn_ + 1;
    }
    if (sysexLen_ == sizeof(kSysexHeader) + 3 && memcmp(sysex_, kSysexHeader, sizeof(kSysexHeader)) == 0 &&
        sysex_[sizeof(kSysexHeader)] == 0x08) {
      freezePercent_ = sysex_[sizeof(kSysexHeader) + 1];
      freeze_ = true;
    }
    if (sysexLen_ == sizeof(kSysexHeader) + 2 && memcmp(sysex_, kSysexHeader, sizeof(kSysexHeader)) == 0) {
      const uint8_t cmd = sysex_[sizeof(kSysexHeader)];
      if (cmd == 0x01) enterBootloader();
      if (cmd == 0x02) screenshotRequested_ = true;
      if (cmd == 0x05) {
        debugRequested_ = true;
        debugAt = millis();
      }
    }
    sysexLen_ = 0;
  }
}

bool UsbMidiOut::takeScreenshotRequest() {
  const bool r = screenshotRequested_;
  screenshotRequested_ = false;
  return r;
}

bool UsbMidiOut::takeUiCommand(uint8_t &mode, uint8_t &track) {
  if (!uiCmd_) return false;
  uiCmd_ = false;
  mode = uiMode_;
  track = uiTrack_;
  return true;
}

// Blocking SysEx write: waits for room in the USB FIFO (debug path only).
static bool writeSysex(const uint8_t *d, size_t n) {
  size_t i = 0;
  while (i < n) {
    const size_t left = n - i;
    midiEventPacket_t pkt{};
    if (left > 3) {
      pkt = {0x04, d[i], d[i + 1], d[i + 2]};
      i += 3;
    } else {
      pkt.header = uint8_t(0x04 + left);  // 05/06/07: ends with 1/2/3 bytes
      pkt.byte1 = d[i];
      pkt.byte2 = left > 1 ? d[i + 1] : 0;
      pkt.byte3 = left > 2 ? d[i + 2] : 0;
      i += left;
    }
    uint32_t start = millis();
    while (!s_midi.writePacket(&pkt)) {
      if (!USB || millis() - start > 500) return false;
      taskYIELD();
    }
  }
  return true;
}

void UsbMidiOut::sendScreenshot(const uint16_t *fb, int w, int h) {
  static uint8_t buf[8 + 320 * 3 + 1];
  for (int x = 0; x < w; ++x) {
    size_t n = 0;
    memcpy(buf, kSysexHeader, sizeof(kSysexHeader));
    n = sizeof(kSysexHeader);
    buf[n++] = 0x03;
    buf[n++] = x & 0x7F;
    buf[n++] = (x >> 7) & 0x7F;
    const uint16_t *col = fb + x * h;  // canvas layout: column x, y reversed
    for (int y = 0; y < h && y < 320; ++y) {
      const uint16_t p = col[h - 1 - y];
      buf[n++] = p & 0x7F;
      buf[n++] = (p >> 7) & 0x7F;
      buf[n++] = (p >> 14) & 0x03;
    }
    buf[n++] = 0xF7;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool ok = writeSysex(buf, n);
    xSemaphoreGive(s_lock);
    if (!ok) return;
  }
}

bool UsbMidiOut::takeFreeze(uint8_t &percent) {
  if (!freeze_) return false;
  freeze_ = false;
  percent = freezePercent_;
  return true;
}

bool UsbMidiOut::takeTouch(InjectedTouch &out) {
  if (touchOut_ == touchIn_) return false;
  out = touches_[touchOut_ % kTouches];
  touchOut_ = touchOut_ + 1;
  return true;
}

bool UsbMidiOut::takeDebugRequest() {
  const bool r = debugRequested_;
  debugRequested_ = false;
  return r;
}

void UsbMidiOut::sendText(const char *text) {
  static uint8_t buf[920];
  size_t n = sizeof(kSysexHeader);
  memcpy(buf, kSysexHeader, n);
  buf[n++] = 0x06;
  for (const char *c = text; *c && n < sizeof(buf) - 1; ++c) buf[n++] = uint8_t(*c) & 0x7F;
  buf[n++] = 0xF7;
  xSemaphoreTake(s_lock, portMAX_DELAY);
  writeSysex(buf, n);
  xSemaphoreGive(s_lock);
}

void UsbMidiOut::poll() {
  midiEventPacket_t pkt;
  while (s_midi.readPacket(&pkt)) {
    const uint8_t cin = pkt.header & 0x0F;
    cinCount[cin]++;
    for (uint8_t b : {pkt.byte1, pkt.byte2, pkt.byte3}) {
      if (b >= 0xF8) realtimeCount[b - 0xF8]++;
    }
    if (cin == 0x0F && pkt.byte1 >= 0xF8) {  // single-byte realtime: clock, start, stop
      if (realtimeHandler_) realtimeHandler_(pkt.byte1);
      continue;
    }
    if (cin == 0x08 || cin == 0x09) {  // note off / on
      if (noteHandler_) noteHandler_((pkt.byte1 & 0x0F) + 1, pkt.byte2, cin == 0x09 ? pkt.byte3 : 0);
      continue;
    }
    const uint8_t n = (cin == 0x4 || cin == 0x7) ? 3 : (cin == 0x6) ? 2 : (cin == 0x5) ? 1 : 0;
    const uint8_t bytes[3] = {pkt.byte1, pkt.byte2, pkt.byte3};
    for (uint8_t i = 0; i < n; ++i) {
      onSysexByte(bytes[i]);
    }
  }
}

#endif  // MIDI_NULL
