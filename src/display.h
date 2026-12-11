#pragma once
#include <Arduino_GFX_Library.h>

// Full frames in PSRAM, pushed to the AXS15231B whole. The panel does not
// handle partial-window updates reliably, so always draw a complete frame.
//
// Four frame buffers: one being drawn (the target), one on its way to the
// panel or shown, and two that a page transition can hold. Frames are sent by
// a task on core 0, so drawing the next one overlaps with sending this one.
namespace display {

bool begin();
Arduino_Canvas *gfx();    // draws into the target buffer
uint16_t *target();       // the frame being drawn
uint16_t *shown();        // the last frame sent to the panel
void flush();             // send the target, then draw into a free buffer; waits for the previous send
void flush(uint16_t *b);  // send a held buffer

// Keep a buffer out of circulation (hold), or give them all back (release).
// Holding the target moves drawing to a free buffer.
void hold(uint16_t *b);
void release();

uint32_t pushUs();  // how long the last send took

}  // namespace display
