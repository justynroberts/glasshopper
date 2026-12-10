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

static const uint8_t kBootloaderSysex[] = {0xF0, 0x7D, 'C', 'Y', 'D', 0x01, 0xF7};

void enterBootloader() { usb_persist_restart(RESTART_BOOTLOADER); }

void UsbMidiOut::begin() {
  // Product/manufacturer names come from USB_PRODUCT / USB_MANUFACTURER in
  // platformio.ini.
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
  if (s_midi.writePacket(&pkt)) {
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
    if (sysexLen_ == sizeof(kBootloaderSysex) &&
        memcmp(sysex_, kBootloaderSysex, sizeof(kBootloaderSysex)) == 0) {
      enterBootloader();
    }
    sysexLen_ = 0;
  }
}

void UsbMidiOut::poll() {
  midiEventPacket_t pkt;
  while (s_midi.readPacket(&pkt)) {
    const uint8_t cin = pkt.header & 0x0F;
    const uint8_t n = (cin == 0x4 || cin == 0x7) ? 3 : (cin == 0x6) ? 2 : (cin == 0x5) ? 1 : 0;
    const uint8_t bytes[3] = {pkt.byte1, pkt.byte2, pkt.byte3};
    for (uint8_t i = 0; i < n; ++i) {
      onSysexByte(bytes[i]);
    }
  }
}

#endif  // MIDI_NULL
