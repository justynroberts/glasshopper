#pragma once
#include <stdint.h>

// AXS15231B integrated touch controller over I2C.
namespace touch {

struct Point {
  bool down;
  int16_t x;  // screen coordinates (after rotation)
  int16_t y;
  int16_t rawX;  // native panel coordinates, for calibration
  int16_t rawY;
};

// Touches are read by their own task every 8 ms and queued with the time they
// happened, so a slow redraw can't hide a tap or make it look like a hold.
struct Event {
  enum Type : uint8_t { Down, Move, Up } type;
  int16_t x, y;  // screen coordinates; for Up, the last position
  uint32_t t;    // millis()
};

bool begin();           // true if the controller ACKs on I2C; starts the task
bool next(Event &out);  // oldest waiting event; false when there are none
void inject(int16_t x, int16_t y, bool down, uint32_t t);  // test hook: SysEx 07

int debug(char *out, int len);  // text for the SysEx 05 report

}  // namespace touch
