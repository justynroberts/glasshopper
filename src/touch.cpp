#include "touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"

namespace touch {

// Read request understood by the AXS15231B touch block: returns an 8-byte
// report (gesture, point count, X hi/lo, Y hi/lo, ...).
static const uint8_t kReadCmd[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0x00, 0x00,
                                     0x00, 0x08, 0x00, 0x00, 0x00};

bool begin() {
  Wire.begin(board::TOUCH_SDA, board::TOUCH_SCL, 400000);
  Wire.beginTransmission(board::TOUCH_ADDR);
  return Wire.endTransmission() == 0;
}

// Map native portrait coordinates to the rotated screen.
static void mapToScreen(int16_t nx, int16_t ny, int16_t &sx, int16_t &sy) {
  switch (board::ROTATION) {
    case 1:
      sx = ny;
      sy = board::PANEL_W - 1 - nx;
      break;
    case 2:
      sx = board::PANEL_W - 1 - nx;
      sy = board::PANEL_H - 1 - ny;
      break;
    case 3:
      sx = board::PANEL_H - 1 - ny;
      sy = nx;
      break;
    default:
      sx = nx;
      sy = ny;
      break;
  }
}

Point read() {
  Point p{false, 0, 0, 0, 0};

  Wire.beginTransmission(board::TOUCH_ADDR);
  Wire.write(kReadCmd, sizeof(kReadCmd));
  if (Wire.endTransmission() != 0) {
    return p;
  }
  uint8_t buf[8] = {0};
  if (Wire.requestFrom(board::TOUCH_ADDR, (uint8_t)sizeof(buf)) != sizeof(buf)) {
    return p;
  }
  for (uint8_t &b : buf) {
    b = Wire.read();
  }

  const uint8_t points = buf[1];
  if (points == 0 || points > 4) {
    return p;
  }
  p.rawX = ((buf[2] & 0x0F) << 8) | buf[3];
  p.rawY = ((buf[4] & 0x0F) << 8) | buf[5];
  if (p.rawX >= board::PANEL_W || p.rawY >= board::PANEL_H) {
    return p;  // out-of-range report, treat as no touch
  }
  mapToScreen(p.rawX, p.rawY, p.x, p.y);
  p.down = true;
  return p;
}

}  // namespace touch
