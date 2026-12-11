// FastBus needs the SPI handle and chip select of Arduino_ESP32QSPI, which
// the library keeps private. This must come before any other include of it.
#include <Arduino.h>
#include <Arduino_DataBus.h>
#include <driver/spi_master.h>
#define private protected
#include <databus/Arduino_ESP32QSPI.h>
#undef private

#include "display.h"

#include "board.h"

namespace display {
namespace {

constexpr int kPixels = board::PANEL_W * board::PANEL_H;
constexpr int kBuffers = 4;

class FrameCanvas : public Arduino_Canvas {
 public:
  using Arduino_Canvas::Arduino_Canvas;
  void setFrame(uint16_t *b) { _framebuffer = b; }
};

// Sends a frame in chunks, byte-swapping the next chunk while the previous
// one is on the wire.
class FastBus : public Arduino_ESP32QSPI {
 public:
  using Arduino_ESP32QSPI::Arduino_ESP32QSPI;
  static constexpr uint32_t kChunk = 4096;  // pixels

  bool allocate() {
    for (auto &c : chunk_) c = static_cast<uint32_t *>(heap_caps_aligned_alloc(16, kChunk * 2, MALLOC_CAP_DMA));
    return chunk_[0] && chunk_[1];
  }

  void sendFrame(const uint16_t *src, uint32_t n) {
    *_csPortClr = _csPinMask;
    bool busy = false, first = true;
    int which = 0;
    while (n) {
      const uint32_t len = n > kChunk ? kChunk : n;
      uint32_t *out = chunk_[which];
      const uint32_t *in = reinterpret_cast<const uint32_t *>(src);
      for (uint32_t i = 0; i < len / 2; ++i) {  // swap the bytes of two pixels at a time
        const uint32_t v = in[i];
        out[i] = ((v & 0x00FF00FF) << 8) | ((v >> 8) & 0x00FF00FF);
      }
      if (busy) spi_device_polling_end(_handle, portMAX_DELAY);
      if (first) {
        _spi_tran_ext.base.flags = SPI_TRANS_MODE_QIO;
        _spi_tran_ext.base.cmd = 0x32;
        _spi_tran_ext.base.addr = 0x003C00;
        first = false;
      } else {
        _spi_tran_ext.base.flags =
            SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
      }
      _spi_tran_ext.base.tx_buffer = out;
      _spi_tran_ext.base.length = len << 4;
      spi_device_polling_start(_handle, _spi_tran, portMAX_DELAY);
      busy = true;
      which ^= 1;
      src += len;
      n -= len;
    }
    if (busy) spi_device_polling_end(_handle, portMAX_DELAY);
    *_csPortSet = _csPinMask;
  }

 private:
  uint32_t *chunk_[2] = {};
};

FastBus *s_bus = nullptr;
Arduino_AXS15231B *s_panel = nullptr;
FrameCanvas *s_canvas = nullptr;
uint16_t *s_buf[kBuffers] = {};
bool s_held[kBuffers] = {};
uint16_t *s_target = nullptr;
uint16_t *s_shown = nullptr;
volatile uint32_t s_pushUs = 0;
uint16_t *volatile s_sending = nullptr;
TaskHandle_t s_task = nullptr;
SemaphoreHandle_t s_idle = nullptr;  // available when nothing is being sent

void retarget() {
  for (int i = 0; i < kBuffers; ++i) {
    if (s_held[i] || s_buf[i] == s_shown) continue;
    s_target = s_buf[i];
    s_canvas->setFrame(s_target);
    return;
  }
}

void pushTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const uint32_t t0 = micros();
    s_panel->startWrite();
    s_panel->writeAddrWindow(0, 0, board::PANEL_W, board::PANEL_H);
    s_bus->sendFrame(s_sending, kPixels);
    s_panel->endWrite();
    s_pushUs = micros() - t0;
    xSemaphoreGive(s_idle);
    vTaskDelay(1);  // sending polls the bus: let core 0's idle task run, its watchdog needs it
  }
}

}  // namespace

bool begin() {
  s_bus = new FastBus(board::LCD_CS, board::LCD_SCK, board::LCD_D0, board::LCD_D1, board::LCD_D2, board::LCD_D3);
  s_panel = new Arduino_AXS15231B(s_bus, GFX_NOT_DEFINED /* RST */, 0 /* rotation */, false /* IPS */, board::PANEL_W,
                                  board::PANEL_H, 0, 0, 0, 0, axs15231b_320480_type1_init_operations,
                                  sizeof(axs15231b_320480_type1_init_operations));
  s_canvas = new FrameCanvas(board::PANEL_W, board::PANEL_H, s_panel, 0, 0, board::ROTATION);
  for (auto &b : s_buf) {
    b = static_cast<uint16_t *>(heap_caps_aligned_alloc(32, kPixels * 2, MALLOC_CAP_SPIRAM));
    if (!b) return false;
  }
  s_target = s_buf[0];
  s_canvas->setFrame(s_target);  // set before begin(), so the canvas doesn't allocate its own
  if (!s_canvas->begin() || !s_bus->allocate()) return false;

  s_idle = xSemaphoreCreateBinary();
  xSemaphoreGive(s_idle);
  // Below the sequencer (10) on the same core, so timing is never held up.
  xTaskCreatePinnedToCore(pushTask, "display", 4096, nullptr, 1, &s_task, 0);

  memset(s_target, 0, kPixels * 2);
  flush();
  delay(40);

  pinMode(board::LCD_BL, OUTPUT);
  digitalWrite(board::LCD_BL, HIGH);
  return true;
}

Arduino_Canvas *gfx() { return s_canvas; }
uint16_t *target() { return s_target; }
uint16_t *shown() { return s_shown; }
uint32_t pushUs() { return s_pushUs; }

void flush(uint16_t *b) {
  xSemaphoreTake(s_idle, portMAX_DELAY);
  s_shown = b;
  s_sending = b;
  xTaskNotifyGive(s_task);
  retarget();
}

void flush() { flush(s_target); }

void hold(uint16_t *b) {
  for (int i = 0; i < kBuffers; ++i) {
    if (s_buf[i] == b) s_held[i] = true;
  }
  if (b == s_target) retarget();
}

void release() {
  for (bool &h : s_held) h = false;
}

}  // namespace display
