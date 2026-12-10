#pragma once
#include "pattern.h"

// Project persistence on the internal flash (LittleFS, the "spiffs"
// partition). Edits are saved a couple of seconds after the last change, and
// never while playing: flash writes stall both cores and would break timing.
namespace storage {

bool load(Project &p);  // false (and p untouched) if nothing valid is stored
void markChanged();
void service(const Project &p, bool playing);  // call from the main loop

}  // namespace storage
