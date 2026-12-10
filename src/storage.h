#pragma once
#include "pattern.h"

// Pattern persistence in NVS. Edits are saved a couple of seconds after the
// last change, so dragging a value does not write flash on every step.
namespace storage {

bool load(Pattern &p);       // false (and p untouched) if nothing valid is stored
void markChanged();
void service(const Pattern &p);  // call from the main loop

}  // namespace storage
