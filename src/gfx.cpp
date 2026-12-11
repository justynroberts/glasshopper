#include "gfx.h"

#pragma GCC optimize("O3")  // per-pixel loops; the default is -Os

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
uint16_t *s_scratch = nullptr;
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

// Walk a rounded rect. edge(x, y, coverage, top, bottom, side) gets the
// border, the two rows under the top edge and the corners, pixel by pixel;
// run(p, offset, n) gets the plain interior as runs of n pixels in memory.
// Columns outside, rows inside (bottom up): that is memory order in the
// canvas, and in PSRAM going across rows costs a cache miss per pixel.
template <typename Edge, typename Run>
inline void spans(int x, int y, int w, int h, int r, Edge edge, Run run) {
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  if (h > H || w <= 0) return;
  static int16_t first[H], last[H];
  static uint8_t covFirst[H], covLast[H];
  for (int j = 0; j < h; ++j) {
    const float inset = cornerInset(j, h, r);
    const float xs = x + inset, xe = x + w - inset;
    first[j] = int16_t(floorf(xs));
    last[j] = int16_t(ceilf(xe) - 1);
    covFirst[j] = uint8_t(fmaxf(0.f, 1.f - (xs - first[j])) * 255.f);
    covLast[j] = uint8_t(fmaxf(0.f, fminf(1.f, xe - last[j])) * 255.f);
  }
  auto slow = [&](int ix, int from, int to) {  // rows from (low on screen) up to `to`
    for (int j = from; j >= to; --j) {
      if (ix < first[j] || ix > last[j]) continue;
      uint32_t cov = 255;
      if (ix == first[j]) cov = covFirst[j];
      if (ix == last[j] && covLast[j] < cov) cov = covLast[j];
      if (cov) edge(ix, y + j, cov, j == 0, j == h - 1, ix == first[j] || ix == last[j]);
    }
  };
  for (int ix = max(0, x); ix < min(W, x + w); ++ix) {
    const bool corner = ix < x + r || ix >= x + w - r;
    int top = corner ? max(r, 2) : 2, bottom = h - 1 - (corner ? max(r, 1) : 1);  // interior rows, inclusive
    top = max(top, -y);
    bottom = min(bottom, H - 1 - y);
    if (ix == x || ix == x + w - 1 || bottom < top) {
      slow(ix, h - 1, 0);
      continue;
    }
    slow(ix, h - 1, bottom + 1);
    const int offset = ix * H + (H - 1 - (y + bottom));
    run(s_fb + offset, offset, bottom - top + 1);
    slow(ix, top - 1, 0);
  }
}

// Blend n pixels towards one colour (alpha 0..255).
inline void blendRun(uint16_t *p, int n, uint16_t c, uint32_t alpha) {
  if (alpha >= 255) {
    for (int i = 0; i < n; ++i) p[i] = c;
    return;
  }
  const uint32_t a = alpha, cr = (c >> 11) * a, cg = ((c >> 5) & 63) * a, cb = (c & 31) * a, ia = 256 - a;
  for (int i = 0; i < n; ++i) {
    const uint32_t d = p[i];
    p[i] = uint16_t((((d >> 11) * ia + cr) >> 8 << 11) | ((((d >> 5) & 63) * ia + cg) >> 8 << 5) |
                    (((d & 31) * ia + cb) >> 8));
  }
}

}  // namespace

bool begin() {
  s_fb = display::target();
  s_bg = static_cast<uint16_t *>(heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM));
  s_blur = static_cast<uint16_t *>(heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM));
  s_scratch = static_cast<uint16_t *>(heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM));
  return s_fb && s_bg && s_blur && s_scratch;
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

void beginFrame(const uint16_t *from) {
  s_fb = display::target();
  memcpy(s_fb, from ? from : s_bg, W * H * 2);
}

void iris(const uint16_t *from, const uint16_t *to, int cx, int cy, float r, RGB rim) {
  s_fb = display::target();
  const uint16_t edge = to565(rim);
  for (int x = 0; x < W; ++x) {
    uint16_t *out = s_fb + x * H;
    const uint16_t *a = from + x * H, *b = to + x * H;
    const float dx = float(x - cx);
    if (fabsf(dx) >= r) {
      memcpy(out, a, H * 2);
      continue;
    }
    const int half = int(sqrtf(r * r - dx * dx));
    const int lo = constrain(H - 1 - (cy + half), 0, H), hi = constrain(H - (cy - half), 0, H);  // memory order
    memcpy(out, a, lo * 2);
    if (hi > lo) memcpy(out + lo, b + lo, (hi - lo) * 2);
    if (hi < H) memcpy(out + hi, a + hi, (H - hi) * 2);
    // The rim is 3 px measured outwards, so it runs longer where the circle is steep.
    const float inner = fmaxf(0.f, r - 3.f);
    if (fabsf(dx) >= inner) {  // the rim's own width at the left and right
      for (int i = lo; i < hi; ++i) out[i] = edge;
      continue;
    }
    const int thick = half - int(sqrtf(inner * inner - dx * dx));
    if (lo > 0) for (int i = lo; i < min(hi, lo + thick + 1); ++i) out[i] = edge;
    if (hi < H) for (int i = max(lo, hi - thick - 1); i < hi; ++i) out[i] = edge;
  }
}

void slide(const uint16_t *from, const uint16_t *to, int shift, int w, int top) {
  s_fb = display::target();
  const int body = H - top;  // rows from `top` down come first in each column
  for (int x = 0; x < W; ++x) {
    uint16_t *out = s_fb + x * H;
    if (x >= w) {
      memcpy(out, to + x * H, H * 2);
      continue;
    }
    const int sx = x + shift;
    const uint16_t *src = sx < 0 ? to + (sx + w) * H : (sx >= w ? to + (sx - w) * H : from + sx * H);
    memcpy(out, src, body * 2);
    memcpy(out + body, to + x * H + body, top * 2);
  }
}

void dim(uint16_t *out, const uint16_t *in) {
  const uint32_t *a = reinterpret_cast<const uint32_t *>(in);
  uint32_t *b = reinterpret_cast<uint32_t *>(out);
  for (int i = 0; i < W * H / 2; ++i) b[i] = (a[i] >> 2) & 0x39E739E7;
}

uint16_t *scratch() { return s_scratch; }

// Frosted glass: the pixel underneath is replaced by the blurred backdrop,
// lightened, with a bright top edge and a faint border.
// The solid themes cap corner radii, but a full circle stays a circle.
static int capRadius(int w, int h, int radius) {
  if (s_theme == 0 || (w == h && radius * 2 >= w)) return radius;
  return min(radius, int(kSolid[s_theme].radius));
}

void glass(int x, int y, int w, int h, int radius, uint8_t fillA, uint8_t borderA, uint8_t highlightA) {
  const uint16_t white = to565(kWhite);
  if (s_theme != 0) {  // solid panel, 1px outline, small corners
    const Solid &st = kSolid[s_theme];
    const uint16_t panel = blend(to565(st.bg), white, s_theme == 2 ? fillA * 2 / 3 + 10 : fillA * 3 / 4);
    const uint16_t edge = s_theme == 2 ? to565(st.edge) : blend(to565(st.bg), white, borderA);
    spans(x, y, w, h, capRadius(w, h, radius), [&](int ix, int iy, uint32_t cov, bool top, bool bottom, bool side) {
      if (ix < 0 || iy < 0 || ix >= W || iy >= H) return;
      uint16_t *p = px(ix, iy);
      *p = blend(*p, (top || bottom || side) ? edge : panel, cov);
    }, [&](uint16_t *p, int, int n) { blendRun(p, n, panel, 255); });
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
  }, [&](uint16_t *p, int offset, int n) {
    memcpy(p, s_blur + offset, n * 2);
    blendRun(p, n, white, fillA);
  });
}

void fill(int x, int y, int w, int h, int radius, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  radius = capRadius(w, h, radius);
  spans(x, y, w, h, radius, [&](int ix, int iy, uint32_t cov, bool, bool, bool) {
    plot(ix, iy, col, (uint32_t(alpha) * cov) >> 8);
  }, [&](uint16_t *p, int, int n) { blendRun(p, n, col, alpha); });
}

void circle(float cx, float cy, float r, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  for (int x = int(cx - r - 1); x <= int(cx + r + 1); ++x) {
    for (int y = int(cy + r + 1); y >= int(cy - r - 1); --y) {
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
  // Inside the sweep: clockwise of the start and anticlockwise of the end (or
  // either, past half a turn). Cross products, as atan2 per pixel is slow.
  const float sx = sinf(a0 / 57.29578f), sy = -cosf(a0 / 57.29578f);
  const float ex = sinf(a1 / 57.29578f), ey = -cosf(a1 / 57.29578f);
  for (int x = int(cx - r - 1); x <= int(cx + r + 1); ++x) {
    for (int y = int(cy + r + 1); y >= int(cy - r - 1); --y) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      const float d2 = dx * dx + dy * dy;
      if (d2 > (r + 1) * (r + 1) || (r - t > 1 && d2 < (r - t - 1) * (r - t - 1))) continue;
      const float d = sqrtf(d2);
      const float cov = fminf(r + 0.5f - d, d - (r - t) + 0.5f);
      if (cov <= 0) continue;
      if (!full) {
        const bool after = sx * dy - sy * dx >= 0, before = ex * dy - ey * dx <= 0;
        if (span <= 180.f ? !(after && before) : !(after || before)) continue;
      }
      plot(x, y, col, uint32_t(alpha * fminf(cov, 1.f)));
    }
  }
}

void ring(float cx, float cy, float r, float t, RGB c, uint8_t alpha) { arc(cx, cy, r, t, 0, 360, c, alpha); }

void icon(const Icon &ic, int x, int y, RGB c, uint8_t alpha) {
  const uint16_t col = to565(c);
  for (int i = 0; i < ic.w; ++i) {
    for (int j = ic.h - 1; j >= 0; --j) {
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
