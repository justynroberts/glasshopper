#include "gfx.h"

#include <Arduino.h>
#include <math.h>
#include <string.h>

#include "board.h"
#include "display.h"

namespace gfx {
namespace {

constexpr int W = board::SCREEN_W;  // 480
constexpr int H = board::SCREEN_H;  // 320

uint16_t *s_fb = nullptr;  // canvas framebuffer
uint16_t *s_bg = nullptr;  // pre-rendered background, same layout

// The canvas runs at rotation 1 and stores each screen column contiguously:
// screen (x, y) lives at x * H + (H - 1 - y).
inline uint16_t *px(int x, int y) { return s_fb + x * H + (H - 1 - y); }

inline uint16_t to565(RGB c) { return uint16_t(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3)); }

inline uint16_t blend(uint16_t d, uint16_t s, uint32_t a) {
  if (a >= 255) return s;
  if (a == 0) return d;
  const int dr = (d >> 11) & 31, dg = (d >> 5) & 63, db = d & 31;
  const int sr = (s >> 11) & 31, sg = (s >> 5) & 63, sb = s & 31;
  const int r = dr + (((sr - dr) * int(a)) >> 8);
  const int g = dg + (((sg - dg) * int(a)) >> 8);
  const int b = db + (((sb - db) * int(a)) >> 8);
  return uint16_t((r << 11) | (g << 5) | b);
}

inline void plot(int x, int y, uint16_t c, uint32_t a) {
  if (x < 0 || y < 0 || x >= W || y >= H) return;
  uint16_t *p = px(x, y);
  *p = blend(*p, c, a);
}

// Horizontal extent of a rounded rect at row j: returns left inset in pixels.
inline float cornerInset(int j, int h, int r) {
  float dy;
  if (j < r) dy = r - j - 0.5f;
  else if (j >= h - r) dy = j - (h - r) + 0.5f;
  else return 0.f;
  const float t = float(r * r) - dy * dy;
  return t > 0 ? r - sqrtf(t) : float(r);
}

// Visit every pixel of a rounded rect with an edge-coverage factor (0..255)
// and flags for the first/last row and the first/last pixel of each row.
template <typename F>
void spans(int x, int y, int w, int h, int r, F fn) {
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  for (int j = 0; j < h; ++j) {
    const float inset = cornerInset(j, h, r);
    const float xs = x + inset, xe = x + w - inset;
    const int ix0 = int(floorf(xs)), ix1 = int(ceilf(xe)) - 1;
    for (int ix = ix0; ix <= ix1; ++ix) {
      float cov = 1.f;
      if (ix == ix0) cov = 1.f - (xs - ix0);
      if (ix == ix1) cov = fminf(cov, xe - ix1);
      if (cov <= 0.f) continue;
      fn(ix, y + j, uint32_t(cov * 255.f), j == 0, j == h - 1, ix == ix0 || ix == ix1);
    }
  }
}

}  // namespace

bool begin() {
  s_fb = display::gfx()->getFramebuffer();
  s_bg = static_cast<uint16_t *>(heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM));
  return s_fb && s_bg;
}

RGB mix(RGB a, RGB b, uint8_t t) {
  return {uint8_t(a.r + ((int(b.r) - a.r) * t) / 255), uint8_t(a.g + ((int(b.g) - a.g) * t) / 255),
          uint8_t(a.b + ((int(b.b) - a.b) * t) / 255)};
}

// Two soft colour fields on near-black: the tint top-left, a rotated-hue
// companion bottom-right. Ordered dithering hides RGB565 banding.
void renderBackground(RGB tint) {
  static const uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  const float base[3] = {9, 9, 12};
  const float c1[3] = {float(tint.r), float(tint.g), float(tint.b)};
  const float c2[3] = {float(tint.g) * 0.6f + 30, float(tint.b) * 0.6f + 20, float(tint.r) * 0.6f + 60};
  const float x1 = 60, y1 = 10, r1 = 330, k1 = 0.34f;
  const float x2 = 470, y2 = 330, r2 = 300, k2 = 0.16f;
  for (int x = 0; x < W; ++x) {
    for (int y = 0; y < H; ++y) {
      const float d1 = ((x - x1) * (x - x1) + (y - y1) * (y - y1)) / (r1 * r1);
      const float d2 = ((x - x2) * (x - x2) + (y - y2) * (y - y2)) / (r2 * r2);
      float f1 = d1 < 1 ? (1 - d1) * (1 - d1) * k1 : 0;
      float f2 = d2 < 1 ? (1 - d2) * (1 - d2) * k2 : 0;
      const float dither = (kBayer[y & 3][x & 3] - 7.5f) * 0.55f;
      int v[3];
      for (int i = 0; i < 3; ++i) {
        float c = base[i] + c1[i] * f1 + c2[i] * f2 + dither;
        v[i] = c < 0 ? 0 : (c > 255 ? 255 : int(c));
      }
      s_bg[x * H + (H - 1 - y)] = to565({uint8_t(v[0]), uint8_t(v[1]), uint8_t(v[2])});
    }
  }
}

void beginFrame() { memcpy(s_fb, s_bg, W * H * 2); }

void glass(int x, int y, int w, int h, int radius, uint8_t fillA, uint8_t borderA, uint8_t highlightA) {
  const uint16_t white = to565(kWhite);
  spans(x, y, w, h, radius, [&](int ix, int iy, uint32_t cov, bool top, bool bottom, bool side) {
    uint32_t a = fillA;
    if (top) a = highlightA;
    else if (iy == y + 1) a = fillA + (highlightA - fillA) / 3;
    else if (bottom || side) a = borderA;
    plot(ix, iy, white, (a * cov) >> 8);
  });
}

void fill(int x, int y, int w, int h, int radius, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  spans(x, y, w, h, radius, [&](int ix, int iy, uint32_t cov, bool, bool, bool) {
    plot(ix, iy, col, (uint32_t(alpha) * cov) >> 8);
  });
}

void circle(float cx, float cy, float r, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  for (int y = int(cy - r - 1); y <= int(cy + r + 1); ++y) {
    for (int x = int(cx - r - 1); x <= int(cx + r + 1); ++x) {
      const float d = sqrtf((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
      const float cov = r + 0.5f - d;
      if (cov > 0) plot(x, y, col, uint32_t(alpha * fminf(cov, 1.f)));
    }
  }
}

void arc(float cx, float cy, float r, float t, float a0, float a1, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  const float span = a1 - a0;
  const bool full = span >= 360.f;
  for (int y = int(cy - r - 1); y <= int(cy + r + 1); ++y) {
    for (int x = int(cx - r - 1); x <= int(cx + r + 1); ++x) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      const float d = sqrtf(dx * dx + dy * dy);
      const float cov = fminf(r + 0.5f - d, d - (r - t) + 0.5f);
      if (cov <= 0) continue;
      if (!full) {
        float ang = atan2f(dx, -dy) * 57.29578f;  // clockwise from 12 o'clock
        float rel = fmodf(ang - a0 + 720.f, 360.f);
        if (rel > span) continue;
      }
      plot(x, y, col, uint32_t(alpha * fminf(cov, 1.f)));
    }
  }
}

void ring(float cx, float cy, float r, float t, RGB c, uint8_t alpha) { arc(cx, cy, r, t, 0, 360, c, alpha); }

void icon(const Icon &ic, int x, int y, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  for (int j = 0; j < ic.h; ++j) {
    for (int i = 0; i < ic.w; ++i) {
      const uint8_t a = ic.alpha[j * ic.w + i];
      if (a) plot(x + i, y + j, col, (uint32_t(a) * alpha) / 255);
    }
  }
}

void iconCentered(const Icon &ic, int cx, int cy, RGB c, uint8_t alpha) {
  icon(ic, cx - ic.w / 2, cy - ic.h / 2, c, alpha);
}

void text(int x, int baseline, const char *s, RGB c, const uint8_t *font) {
  Arduino_Canvas *g = display::gfx();
  g->setFont(font);
  g->setTextColor(to565(c));
  g->setCursor(x, baseline);
  g->print(s);
}

void textCentered(int cx, int baseline, const char *s, RGB c, const uint8_t *font, int cw) {
  text(cx - int(strlen(s)) * cw / 2, baseline, s, c, font);
}

}  // namespace gfx
