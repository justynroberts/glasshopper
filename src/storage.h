#pragma once
#include "pattern.h"

// Keeping the project safe. Stopped: saved to internal flash two seconds after
// the last edit. Playing: flash writes would stall both cores and break the
// timing, so edits go to the TF card instead, from a background task; without
// a card they wait for Stop, and unsaved() is true meanwhile. At boot the
// newest copy wins, whichever it is.
namespace storage {

bool load(Project &p);  // false (and p untouched) if nothing valid is stored
void markChanged();
void service(const Project &p, bool playing);  // call from the main loop
bool unsaved();  // edits that exist only in memory

}  // namespace storage
