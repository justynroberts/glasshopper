#pragma once
// Pin map for the Guition JC3248W535 (ESP32-S3, AXS15231B panel + touch).
// Display pins come from the GFX Library for Arduino device config for this board.

#include <stdint.h>

namespace board {

constexpr int LCD_CS = 45;
constexpr int LCD_SCK = 47;
constexpr int LCD_D0 = 21;
constexpr int LCD_D1 = 48;
constexpr int LCD_D2 = 40;
constexpr int LCD_D3 = 39;
constexpr int LCD_BL = 1;

constexpr int TOUCH_SDA = 4;
constexpr int TOUCH_SCL = 8;
constexpr uint8_t TOUCH_ADDR = 0x3B;

// TF card slot on SPI3 (the display owns SPI2). Commonly documented pins for
// this board; to be confirmed against the schematic if the card is not found.
constexpr int SD_CS = 10;
constexpr int SD_MOSI = 11;
constexpr int SD_SCK = 12;
constexpr int SD_MISO = 13;

// Panel is natively 320x480 portrait; the UI runs landscape.
constexpr int PANEL_W = 320;
constexpr int PANEL_H = 480;
constexpr int SCREEN_W = 480;
constexpr int SCREEN_H = 320;
constexpr uint8_t ROTATION = 1;  // 0..3; flip to 3 if the image is upside down

}  // namespace board
