#include "display.h"

#include "board.h"

namespace display {

static Arduino_DataBus *s_bus = nullptr;
static Arduino_GFX *s_panel = nullptr;
static Arduino_Canvas *s_canvas = nullptr;

bool begin() {
  s_bus = new Arduino_ESP32QSPI(board::LCD_CS, board::LCD_SCK, board::LCD_D0, board::LCD_D1,
                                board::LCD_D2, board::LCD_D3);
  s_panel = new Arduino_AXS15231B(s_bus, GFX_NOT_DEFINED /* RST */, 0 /* rotation */,
                                  false /* IPS */, board::PANEL_W, board::PANEL_H, 0, 0, 0, 0,
                                  axs15231b_320480_type1_init_operations,
                                  sizeof(axs15231b_320480_type1_init_operations));
  s_canvas = new Arduino_Canvas(board::PANEL_W, board::PANEL_H, s_panel, 0, 0, board::ROTATION);

  if (!s_canvas->begin()) {
    return false;
  }
  s_canvas->fillScreen(0x0000);
  s_canvas->flush();

  pinMode(board::LCD_BL, OUTPUT);
  digitalWrite(board::LCD_BL, HIGH);
  return true;
}

Arduino_Canvas *gfx() { return s_canvas; }

void flush() { s_canvas->flush(); }

}  // namespace display
