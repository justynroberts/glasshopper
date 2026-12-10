#include <Arduino.h>

#include "midi_out.h"

#ifdef MIDI_NULL
void NullMidiOut::send(const uint8_t *msg, uint8_t len) {
  stats_.sent++;
  Serial.printf("midi %02X %02X %02X\n", msg[0], len > 1 ? msg[1] : 0, len > 2 ? msg[2] : 0);
}

void enterBootloader() { ESP.restart(); }
#endif
