#include "touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"

namespace touch {

// Read request understood by the AXS15231B touch block: returns an 8-byte
// report (gesture, point count, X hi/lo, Y hi/lo, ...).
static const uint8_t kReadCmd[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0x00, 0x00,
                                     0x00, 0x08, 0x00, 0x00, 0x00};

static QueueHandle_t s_queue;
static volatile bool s_injecting;

static void push(Event::Type type, int16_t x, int16_t y, uint32_t t, TickType_t wait) {
  const Event e{type, x, y, t};
  xQueueSend(s_queue, &e, wait);
}

static Point read();

static void task(void *) {
  constexpr uint32_t kReleaseMs = 30;  // no touch for this long (and two reads) is a lift:
  bool down = false;                   // the panel drops single reads mid-touch
  int empty = 0;
  uint32_t emptySince = 0;
  Point last{};
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(8));
    const Point p = read();
    const uint32_t now = millis();
    if (s_injecting) continue;
    if (p.down) {
      empty = 0;
      if (!down) {
        down = true;
        last = p;
        push(Event::Down, p.x, p.y, now, pdMS_TO_TICKS(500));
      } else if ((p.x != last.x || p.y != last.y) && uxQueueSpacesAvailable(s_queue) > 8) {
        last = p;  // when the queue is nearly full the move is sent on a later read
        push(Event::Move, p.x, p.y, now, 0);
      }
    } else if (down) {
      if (empty++ == 0) emptySince = now;
      if (empty >= 2 && now - emptySince >= kReleaseMs) {
        down = false;
        push(Event::Up, last.x, last.y, emptySince, pdMS_TO_TICKS(500));
      }
    }
  }
}

bool begin() {
  Wire.begin(board::TOUCH_SDA, board::TOUCH_SCL, 400000);
  Wire.beginTransmission(board::TOUCH_ADDR);
  const bool ok = Wire.endTransmission() == 0;
  s_queue = xQueueCreate(64, sizeof(Event));
  xTaskCreatePinnedToCore(task, "touch", 3072, nullptr, 5, nullptr, 1);  // above the UI loop
  return ok;
}

bool next(Event &out) { return s_queue && xQueueReceive(s_queue, &out, 0) == pdTRUE; }

void inject(int16_t x, int16_t y, bool down, uint32_t t) {
  push(!down ? Event::Up : (s_injecting ? Event::Move : Event::Down), x, y, t, 0);
  s_injecting = down;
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

// Diagnostics for the SysEx 05 report: totals, the last raw report, and the
// last changes between touched and not touched.
static uint32_t s_reads, s_errors, s_downs, s_odd;
static uint8_t s_last[8];
struct Edge { uint32_t t; uint8_t raw[6]; bool down; };
static Edge s_edges[12];
static int s_edgeHead;

int debug(char *out, int len) {
  int n = snprintf(out, len, "touch reads %lu err %lu down %lu odd %lu last", (unsigned long)s_reads,
                   (unsigned long)s_errors, (unsigned long)s_downs, (unsigned long)s_odd);
  for (uint8_t b : s_last) n += snprintf(out + n, len - n, " %02x", b);
  n += snprintf(out + n, len - n, " now %lu edges", (unsigned long)millis());
  for (int k = 0; k < 12 && n < len - 32; ++k) {
    const Edge &e = s_edges[(s_edgeHead + k) % 12];
    if (!e.t) continue;
    n += snprintf(out + n, len - n, " %lu%c", (unsigned long)e.t, e.down ? 'D' : 'U');
    for (uint8_t b : e.raw) n += snprintf(out + n, len - n, "%02x", b);
  }
  return n;
}

static Point readRaw();

static Point read() {
  const Point p = readRaw();
  static bool was = false;
  s_reads++;
  if (p.down) s_downs++;
  if (p.down != was) {
    was = p.down;
    Edge &e = s_edges[s_edgeHead];
    s_edgeHead = (s_edgeHead + 1) % 12;
    e.t = millis();
    e.down = p.down;
    memcpy(e.raw, s_last, sizeof(e.raw));
  }
  return p;
}

static Point readRaw() {
  Point p{false, 0, 0, 0, 0};

  Wire.beginTransmission(board::TOUCH_ADDR);
  Wire.write(kReadCmd, sizeof(kReadCmd));
  if (Wire.endTransmission() != 0) {
    s_errors++;
    return p;
  }
  uint8_t buf[8] = {0};
  if (Wire.requestFrom(board::TOUCH_ADDR, (uint8_t)sizeof(buf)) != sizeof(buf)) {
    s_errors++;
    return p;
  }
  for (uint8_t &b : buf) {
    b = Wire.read();
  }
  memcpy(s_last, buf, sizeof(s_last));

  const uint8_t points = buf[1];
  if (points == 0 || points > 4) {
    if (points) s_odd++;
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
