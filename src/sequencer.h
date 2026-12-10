#pragma once
#include <stdint.h>

#include "midi_out.h"
#include "pattern.h"

// Timing engine. An esp_timer fires every engine tick (96 PPQN) and wakes a
// task on core 0, which is the ONLY place MIDI is sent from: step notes,
// note-offs, MIDI clock (24 PPQN), start/stop, program changes and UI previews.
namespace seq {

void begin(MidiOut *out, Pattern *pattern);

void play();
void stop();
bool playing();

void setBpm(uint16_t bpm);  // also stored in the pattern by the caller

// Current step of a track, or -1 when stopped.
int8_t position(int track);
// Increments every time any track advances; the UI redraws when it changes.
uint32_t stepCounter();

// Play a short note now (e.g. when a step is edited), from any task.
void preview(uint8_t channel, uint8_t note, uint8_t vel);
// Send a program change now, from any task.
void sendProgram(uint8_t channel, uint8_t program);

}  // namespace seq
