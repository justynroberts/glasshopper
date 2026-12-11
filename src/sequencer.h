#pragma once
#include <stdint.h>

#include "midi_out.h"
#include "pattern.h"

// Timing engine. An esp_timer fires every engine tick (96 PPQN) and wakes a
// task on core 0, which is the ONLY place MIDI is sent from: step notes,
// note-offs, MIDI clock (24 PPQN), start/stop, program changes and UI previews.
namespace seq {

void begin(MidiOut *out, Project *project);

// Start from a pattern (pattern mode) or a chain entry (song mode).
void play(int pattern, int chainPos);
void stop();
bool playing();

void setBpm(uint16_t bpm);  // also stored in the project by the caller; ignored on external clock
// Tempo of the incoming MIDI clock, or 0 when none is arriving.
uint16_t externalBpm();
// Debug: clocks handled, and the last few clock-to-clock gaps in microseconds.
void clockDebug(char *out, int len);

// Current step of a track in the playing pattern, or -1 when stopped.
int8_t position(int track);
// Slot its rhythm last reached, or -1 when it isn't holding any notes.
int8_t grooveSlot(int track);
int currentPattern();
int queuedPattern();  // -1 if none
int chainPosition();
// Pattern mode: switch to this pattern when the current one ends.
void queuePattern(int pattern);
// Increments every time any track advances; the UI redraws when it changes.
uint32_t stepCounter();
// Quarter notes since the current pattern started.
uint32_t beat();

// Solo: while any track is soloed only those sound. Bit n = track n. Not saved.
void setSolo(uint16_t mask);
uint16_t solo();

// Recording: while armed and playing, incoming notes are written to `track`
// at the nearest step (a drum note goes to the drum track with that sound).
void record(bool on);
bool recording();
void setRecordTrack(int track);
uint32_t recorded();  // goes up with every note written, for the UI to redraw and save

// Play a short note now (e.g. when a step is edited), from any task.
void preview(uint8_t channel, uint8_t note, uint8_t vel);
// Send a program change now, from any task.
void sendControl(uint8_t channel, uint8_t cc, uint8_t value);  // hear a drawn automation value at once
void sendProgram(uint8_t channel, uint8_t program);

}  // namespace seq
