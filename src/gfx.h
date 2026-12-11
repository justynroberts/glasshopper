#pragma once
#include <stdint.h>

#include "icons.h"

// Compositing layer on top of the PSRAM canvas: a pre-rendered colour-field
// background, translucent "glass" panels, antialiased circles/rings/arcs and
// tinted icon masks. All coordinates are landscape screen pixels (480x320).
namespace gfx {

struct RGB {
  uint8_t r, g, b;
};

constexpr RGB kWhite{0xF2, 0xF2, 0xF4};
constexpr RGB kInk{0x0B, 0x0B, 0x0E};  // text on bright fills
constexpr RGB kGrey{0x9A, 0x9A, 0xA2};

bool begin();                       // after display::begin()
// 0 = glass (blurred backdrop, soft corners), 1 = flat (matte panels, small
// corners, dot grid), 2 = studio (mid-grey, dark divider lines, square-ish
// corners, no pattern). Call renderBackground() after changing it.
void setTheme(uint8_t theme);
uint8_t theme();
void renderBackground(RGB tint);    // slow (~tens of ms): call on track change only
void beginFrame(const uint16_t *from = nullptr);  // start a frame on the background, or on another image

// Page transitions, composed from two finished frames into the target.
// iris: `to` shows inside a circle, with a rim in the given colour.
// slide: `to` pushes `from` sideways by `shift` px (positive = leftwards)
// within the area x < w, y >= top; the rest is already `to`.
void iris(const uint16_t *from, const uint16_t *to, int cx, int cy, float r, RGB rim);
void slide(const uint16_t *from, const uint16_t *to, int shift, int w, int top);
void dim(uint16_t *out, const uint16_t *in);  // a quarter of the brightness
uint16_t *scratch();                          // one spare frame, for the dimmed page

// Frosted panel: background lightened, bright top edge, faint border.
void glass(int x, int y, int w, int h, int radius, uint8_t fill = 22, uint8_t border = 44,
           uint8_t highlight = 110);
void fill(int x, int y, int w, int h, int radius, RGB c, uint8_t alpha = 255);

void circle(float cx, float cy, float r, RGB c, uint8_t alpha = 255);
void ring(float cx, float cy, float r, float thickness, RGB c, uint8_t alpha = 255);
// Degrees clockwise from 12 o'clock; a0 may be negative.
void arc(float cx, float cy, float r, float thickness, float a0, float a1, RGB c, uint8_t alpha = 255);

void icon(const Icon &ic, int x, int y, RGB c, uint8_t alpha = 255);
void iconCentered(const Icon &ic, int cx, int cy, RGB c, uint8_t alpha = 255);

// U8g2 monospaced fonts; cw = glyph width for centring.
void text(int x, int baseline, const char *s, RGB c, const uint8_t *font);
void textCentered(int cx, int baseline, const char *s, RGB c, const uint8_t *font, int cw);
// Proportional font, centred on (cx, cy) by measured bounds, with an optional
// soft drop shadow for legibility on bright fills.
void textBoxCentered(int cx, int cy, const char *s, RGB c, const uint8_t *font, bool shadow);

RGB mix(RGB a, RGB b, uint8_t t);  // t=0 -> a, 255 -> b

}  // namespace gfx
