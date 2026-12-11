#pragma once
#include <stdint.h>

#include "pattern.h"

// Project files (all patterns, the chain and track settings) on the TF card: /cydsynth/p01.cyd .. p16.cyd.
namespace sdcard {

constexpr int kSlots = 16;

bool refresh();                 // (re)mount the card and rescan the slots; true if mounted
bool mounted();
int debug(char *out, int len);  // longest wait for the card and longest use since the last call; (r)efresh, (s)ave, (l)oad, (a)utosave
bool slotUsed(int slot);        // slot 0..15
bool save(int slot, const Project &p);
bool load(int slot, Project &p);  // p untouched on failure

// Autosaves while playing: two files used in turn, so one is always whole.
// loadAuto only accepts this board's own files, newer than `newerThan`.
bool saveAuto(int which, const Project &p, uint32_t revision);
bool loadAuto(int which, Project &p, uint32_t newerThan, uint32_t *revision);

}  // namespace sdcard
