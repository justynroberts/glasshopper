#pragma once
#include <stdint.h>

#include "pattern.h"

// Pattern files on the TF card: /cydsynth/p01.cyd .. p16.cyd.
namespace sdcard {

constexpr int kSlots = 16;

bool refresh();                 // (re)mount the card and rescan the slots; true if mounted
bool mounted();
bool slotUsed(int slot);        // slot 0..15
bool save(int slot, const Pattern &p);
bool load(int slot, Pattern &p);  // p untouched on failure

}  // namespace sdcard
