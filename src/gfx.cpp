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
uint16_t *s_bg = nullptr;    // pre-rendered background, same layout
uint16_t *s_blur = nullptr;  // blurred copy: what glass panels show through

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
  s_blur = static_cast<uint16_t *>(heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM));
  return s_fb && s_bg && s_blur;
}

RGB mix(RGB a, RGB b, uint8_t t) {
  return {uint8_t(a.r + ((int(b.r) - a.r) * t) / 255), uint8_t(a.g + ((int(b.g) - a.g) * t) / 255),
          uint8_t(a.b + ((int(b.b) - a.b) * t) / 255)};
}

// Box blur along one axis of a planar channel buffer (running sum, clamped edges).
static void blurLine(const uint8_t *src, uint8_t *dst, int n, int stride, int r) {
  int sum = 0;
  for (int i = -r; i <= r; ++i) sum += src[constrain(i, 0, n - 1) * stride];
  const int win = 2 * r + 1;
  for (int i = 0; i < n; ++i) {
    dst[i * stride] = uint8_t(sum / win);
    sum += src[constrain(i + r + 1, 0, n - 1) * stride] - src[constrain(i - r, 0, n - 1) * stride];
  }
}

// Gentle backdrop: two soft colour fields on near-black, faint concentric
// rings spreading from the top-left (like a speaker cone), and a fine dot
// grid. The rings and dots exist so the frosted glass visibly blurs
// something. Ordered dithering hides RGB565 banding.
uint8_t s_theme = 0;
void setTheme(uint8_t t) { s_theme = t; }
uint8_t theme() { return s_theme; }

// Solid themes: panel colours and corner cap.
struct Solid {
  RGB bg, dot;
  bool dots;
  RGB edge;        // panel outline
  uint8_t radius;  // corner cap
};
const Solid kSolid[3] = {
    {},
    {{0x12, 0x12, 0x13}, {0x30, 0x30, 0x33}, true, {0x5A, 0x5A, 0x5E}, 4},  // flat
    {{0x2C, 0x2C, 0x2C}, {}, false, {0x16, 0x16, 0x16}, 2},                  // studio
};

// Flat and studio: a plain backdrop (flat adds a dot grid), nothing to blur.
static void renderSolid() {
  const Solid &st = kSolid[s_theme];
  const uint16_t bg = to565(st.bg), dot = to565(st.dot);
  for (int x = 0; x < W; ++x) {
    for (int y = 0; y < H; ++y) {
      const bool d = st.dots && (x % 16 == 8) && (y % 16 == 8);
      s_bg[x * H + (H - 1 - y)] = d ? dot : bg;
    }
  }
  memcpy(s_blur, s_bg, W * H * 2);
}

void renderBackground(RGB tint) {
  if (s_theme != 0) {
    renderSolid();
    return;
  }
  static const uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  const float base[3] = {9, 9, 12};
  const float c1[3] = {float(tint.r), float(tint.g), float(tint.b)};
  const float c2[3] = {float(tint.g) * 0.6f + 30, float(tint.b) * 0.6f + 20, float(tint.r) * 0.6f + 60};
  const float x1 = 60, y1 = 10, r1 = 330, k1 = 0.34f;
  const float x2 = 470, y2 = 330, r2 = 300, k2 = 0.16f;
  const float rx = -60, ry = -80, ringGap = 38.f;

  // Planar 8-bit channels for the blur pass (3 x 150 KB in PSRAM).
  uint8_t *ch[3];
  for (auto &c : ch) c = static_cast<uint8_t *>(heap_caps_malloc(W * H, MALLOC_CAP_SPIRAM));

  for (int x = 0; x < W; ++x) {
    for (int y = 0; y < H; ++y) {
      const float d1 = ((x - x1) * (x - x1) + (y - y1) * (y - y1)) / (r1 * r1);
      const float d2 = ((x - x2) * (x - x2) + (y - y2) * (y - y2)) / (r2 * r2);
      const float f1 = d1 < 1 ? (1 - d1) * (1 - d1) * k1 : 0;
      const float f2 = d2 < 1 ? (1 - d2) * (1 - d2) * k2 : 0;
      // Rings: thin soft lines, fading out with distance.
      const float dr = sqrtf((x - rx) * (x - rx) + (y - ry) * (y - ry));
      float ring = 0.5f + 0.5f * cosf(dr * (6.2831853f / ringGap));
      ring = ring * ring;
      ring = ring * ring;
      ring = ring * ring * 26.f * fmaxf(0.f, 1.f - dr / 720.f);
      // Dots every 20 px.
      const bool dot = (x % 20 == 10 || x % 20 == 11) && (y % 20 == 10 || y % 20 == 11);
      const float dither = (kBayer[y & 3][x & 3] - 7.5f) * 0.55f;
      const int idx = x * H + (H - 1 - y);
      for (int i = 0; i < 3; ++i) {
        float c = base[i] + c1[i] * f1 + c2[i] * f2 + ring * (0.55f + 0.45f * c1[i] / 255.f) + (dot ? 16.f : 0.f) +
                  dither;
        ch[i][idx] = uint8_t(c < 0 ? 0 : (c > 255 ? 255 : c));
      }
    }
  }
  for (int i = 0; i < W * H; ++i) s_bg[i] = to565({ch[0][i], ch[1][i], ch[2][i]});

  // Two box-blur passes per axis approximate a Gaussian of about 10 px.
  uint8_t *tmp = static_cast<uint8_t *>(heap_caps_malloc(W * H, MALLOC_CAP_SPIRAM));
  for (int i = 0; i < 3; ++i) {
    for (int pass = 0; pass < 2; ++pass) {
      for (int x = 0; x < W; ++x) blurLine(ch[i] + x * H, tmp + x * H, H, 1, 7);  // along y (contiguous)
      for (int j = 0; j < H; ++j) blurLine(tmp + j, ch[i] + j, W, H, 7);          // along x
    }
  }
  for (int i = 0; i < W * H; ++i) s_blur[i] = to565({ch[0][i], ch[1][i], ch[2][i]});
  heap_caps_free(tmp);
  for (auto &c : ch) heap_caps_free(c);
}

void beginFrame() { memcpy(s_fb, s_bg, W * H * 2); }

// Frosted glass: the pixel underneath is replaced by the blurred backdrop,
// lightened, with a bright top edge and a faint border.
void glass(int x, int y, int w, int h, int radius, uint8_t fillA, uint8_t borderA, uint8_t highlightA) {
  const uint16_t white = to565(kWhite);
  if (s_theme != 0) {  // solid panel, 1px outline, small corners
    const Solid &st = kSolid[s_theme];
    const uint16_t panel = blend(to565(st.bg), white, s_theme == 2 ? fillA * 2 / 3 + 10 : fillA * 3 / 4);
    const uint16_t edge = s_theme == 2 ? to565(st.edge) : blend(to565(st.bg), white, borderA);
    spans(x, y, w, h, radius < st.radius ? radius : st.radius, [&](int ix, int iy, uint32_t cov, bool top, bool bottom, bool side) {
      if (ix < 0 || iy < 0 || ix >= W || iy >= H) return;
      uint16_t *p = px(ix, iy);
      *p = blend(*p, (top || bottom || side) ? edge : panel, cov);
    });
    return;
  }
  spans(x, y, w, h, radius, [&](int ix, int iy, uint32_t cov, bool top, bool bottom, bool side) {
    if (ix < 0 || iy < 0 || ix >= W || iy >= H) return;
    uint32_t a = fillA;
    if (top) a = highlightA;
    else if (iy == y + 1) a = fillA + (highlightA - fillA) / 3;
    else if (bottom || side) a = borderA;
    uint16_t *p = px(ix, iy);
    const uint16_t frosted = blend(s_blur[ix * H + (H - 1 - iy)], white, a);
    *p = blend(*p, frosted, cov);
  });
}

void fill(int x, int y, int w, int h, int radius, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  if (s_theme != 0 && radius > kSolid[s_theme].radius) radius = kSolid[s_theme].radius;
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

void textBoxCentered(int cx, int cy, const char *s, RGB c, const uint8_t *font, bool shadow) {
  Arduino_Canvas *g = display::gfx();
  g->setFont(font);
  int16_t x1, y1;
  uint16_t w, h;
  g->getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  const int x = cx - int(w) / 2 - x1;
  const int base = cy - int(h) / 2 - y1;
  if (shadow) {
    // Drop shadow: the glyphs drawn first in a dark shade, offset down-right.
    g->setTextColor(to565(mix(kInk, c, 70)));
    g->setCursor(x + 1, base + 2);
    g->print(s);
  }
  g->setTextColor(to565(c));
  g->setCursor(x, base);
  g->print(s);
}

}  // namespace gfx
