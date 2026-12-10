#pragma once
#include <Arduino_GFX_Library.h>

// Full-frame canvas in PSRAM, pushed to the AXS15231B in one transfer.
// The panel does not handle partial-window updates reliably, so always
// draw into the canvas and call display::flush().
namespace display {

bool begin();
Arduino_Canvas *gfx();
void flush();

}  // namespace display
