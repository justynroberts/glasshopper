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

bool begin();     // returns true if the controller ACKs on I2C
Point read();

}  // namespace touch
