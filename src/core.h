// Screen Ruler's logic that needs no Windows: settings.txt, finding edges in the screen's picture,
// the measurement texts, and the loupe. tests/core_test.cpp checks it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace core {

inline bool IsWs(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

inline std::string_view Trim(std::string_view s) {
  while (!s.empty() && IsWs(s.front())) s.remove_prefix(1);
  while (!s.empty() && IsWs(s.back())) s.remove_suffix(1);
  return s;
}

inline std::vector<std::string_view> Lines(std::string_view s) {
  std::vector<std::string_view> v;
  while (!s.empty()) {
    const size_t nl = s.find('\n');
    v.push_back(s.substr(0, nl));
    if (nl == std::string_view::npos) break;
    s.remove_prefix(nl + 1);
  }
  return v;
}

inline void Json(std::string& o, std::string_view s) {
  static const char hex[] = "0123456789abcdef";
  o += '"';
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if (c == '"' || c == '\\') {
      o += '\\';
      o += ch;
    } else if (c < 0x20) {
      o += "\\u00";
      o += hex[c >> 4];
      o += hex[c & 15];
    } else {
      o += ch;
    }
  }
  o += '"';
}

// ---------- settings ----------
constexpr int kZooms[] = {31, 21, 15, 11, 9, 7, 5};  // loupe: screen pixels across, far to near
constexpr int kZoomCount = (int)(sizeof kZooms / sizeof kZooms[0]);

struct Settings {
  std::string lang = "auto";    // auto (follow Windows), en or zh-TW
  std::string mode = "bounds";  // how measuring starts: bounds, cross, horizontal or vertical
  int tolerance = 10;           // 0-64: how different a color must be to count as an edge
  int zoom = 2;                 // the loupe's zoom, an index into kZooms
  bool loupe = true;
  bool trayTip = false;         // the "still in the tray" note was shown once
};

inline bool IsMode(std::string_view v) { return v == "bounds" || v == "cross" || v == "horizontal" || v == "vertical"; }

inline bool ParseInt(std::string_view v, int lo, int hi, int& out) {
  if (v.empty() || v.size() > 4) return false;
  int n = 0;
  for (const char c : v) {
    if (c < '0' || c > '9') return false;
    n = n * 10 + (c - '0');
  }
  if (n < lo || n > hi) return false;
  out = n;
  return true;
}

inline bool SetValue(Settings& s, std::string_view k, std::string_view v) {
  k = Trim(k);
  v = Trim(v);
  if (k == "lang") {
    s.lang = v == "en" || v == "zh-TW" ? std::string(v) : "auto";
    return true;
  }
  if (k == "mode") {
    if (!IsMode(v)) return false;
    s.mode = std::string(v);
    return true;
  }
  if (k == "tolerance") return ParseInt(v, 0, 64, s.tolerance);
  if (k == "zoom") return ParseInt(v, 0, kZoomCount - 1, s.zoom);
  if (k == "loupe" || k == "trayTip") {
    if (v != "0" && v != "1") return false;
    (k == "loupe" ? s.loupe : s.trayTip) = v == "1";
    return true;
  }
  return false;
}

inline Settings LoadSettings(std::string_view text) {
  Settings s;
  for (auto line : Lines(text)) {
    const size_t eq = line.find('=');
    if (eq != std::string_view::npos) SetValue(s, line.substr(0, eq), line.substr(eq + 1));
  }
  return s;
}

inline std::string SaveSettings(const Settings& s) {
  return "lang=" + s.lang + "\nmode=" + s.mode + "\ntolerance=" + std::to_string(s.tolerance) + "\nzoom=" + std::to_string(s.zoom) +
         "\nloupe=" + (s.loupe ? "1" : "0") + "\ntrayTip=" + (s.trayTip ? "1" : "0") + "\n";
}

inline std::string SettingsJson(const Settings& s) {
  std::string o = "{\"lang\":";
  Json(o, s.lang);
  o += ",\"mode\":";
  Json(o, s.mode);
  return o + ",\"tolerance\":" + std::to_string(s.tolerance) + ",\"zoom\":" + std::to_string(s.zoom) + ",\"loupe\":" + (s.loupe ? "true" : "false") + "}";
}

// ---------- pixels (0x00RRGGBB) ----------
inline unsigned Red(uint32_t p) { return (p >> 16) & 255; }
inline unsigned Green(uint32_t p) { return (p >> 8) & 255; }
inline unsigned Blue(uint32_t p) { return p & 255; }
inline uint32_t Pixel(unsigned r, unsigned g, unsigned b) { return (r & 255) << 16 | (g & 255) << 8 | (b & 255); }
inline bool IsLight(uint32_t p) { return Red(p) * 299 + Green(p) * 587 + Blue(p) * 114 >= 140000; }
inline uint32_t Mix(uint32_t a, uint32_t b, unsigned k) {  // k/255 of b
  const auto m = [&](unsigned x, unsigned y) { return (x * (255 - k) + y * k) / 255; };
  return Pixel(m(Red(a), Red(b)), m(Green(a), Green(b)), m(Blue(a), Blue(b)));
}
// Two colors the same within `tol` on every channel.
inline bool Near(uint32_t a, uint32_t b, int tol) {
  return std::abs((int)Red(a) - (int)Red(b)) <= tol && std::abs((int)Green(a) - (int)Green(b)) <= tol &&
         std::abs((int)Blue(a) - (int)Blue(b)) <= tol;
}

// ---------- edges ----------
// From (x, y), the last pixel in direction (dx, dy) still the start's color (within `tol`): where
// the next one is an edge or past the picture.
inline int Reach(const uint32_t* px, int w, int h, int x, int y, int dx, int dy, int tol) {
  if (x < 0 || y < 0 || x >= w || y >= h) return dx ? x : y;
  const uint32_t start = px[(size_t)y * w + x];
  int cx = x, cy = y;
  for (;;) {
    const int nx = cx + dx, ny = cy + dy;
    if (nx < 0 || ny < 0 || nx >= w || ny >= h || !Near(px[(size_t)ny * w + nx], start, tol)) break;
    cx = nx, cy = ny;
  }
  return dx ? cx : cy;
}

// The span around (x, y) of the start's color: left, right (x), top, bottom (y), all inclusive.
struct Cross {
  int left = 0, right = 0, top = 0, bottom = 0;
  int Width() const { return right - left + 1; }
  int Height() const { return bottom - top + 1; }
};
inline Cross CrossAt(const uint32_t* px, int w, int h, int x, int y, int tol) {
  return {Reach(px, w, h, x, y, -1, 0, tol), Reach(px, w, h, x, y, 1, 0, tol), Reach(px, w, h, x, y, 0, -1, tol),
          Reach(px, w, h, x, y, 0, 1, tol)};
}

// A rectangle from two corners in any order, both pixels included, clipped to w x h.
struct Rect {
  int left = 0, top = 0, right = -1, bottom = -1;  // inclusive; empty when right < left
  int Width() const { return right - left + 1; }
  int Height() const { return bottom - top + 1; }
};
inline Rect Span(int x0, int y0, int x1, int y1, int w, int h) {
  Rect r{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
  r.left = std::max(r.left, 0), r.top = std::max(r.top, 0), r.right = std::min(r.right, w - 1), r.bottom = std::min(r.bottom, h - 1);
  return r;
}

// ---------- texts ----------
// Pixels as the app sees them at `scalePct` (the monitor's scaling): 150% makes 120 px 80.
inline int Logical(int px, int scalePct) { return scalePct > 0 ? (int)std::lround(px * 100.0 / scalePct) : px; }

// What a measurement says: "120 × 80" (or "120" for one line), and in a second line the same at
// 100% when the monitor is scaled ("80 × 53 at 150%"; empty at 100%).
struct Label {
  std::string main, scaled, copy;
};
inline Label MakeLabel(int w, int h, int scalePct, const char* atWord) {
  Label l;
  const std::string x = " \xC3\x97 ";  // ×
  if (w > 0 && h > 0) l.main = std::to_string(w) + x + std::to_string(h) + " px", l.copy = std::to_string(w) + x + std::to_string(h);
  else l.main = std::to_string(std::max(w, h)) + " px", l.copy = std::to_string(std::max(w, h));
  if (scalePct != 100 && scalePct > 0) {
    const std::string lw = std::to_string(Logical(w, scalePct)), lh = std::to_string(Logical(h, scalePct));
    l.scaled = (w > 0 && h > 0 ? lw + x + lh : w > 0 ? lw : lh) + " " + atWord + " " + std::to_string(scalePct) + "%";
  }
  return l;
}

// ---------- the loupe ----------
constexpr int kLoupeCss = 150;  // about this wide in CSS pixels, at any zoom

struct Loupe {
  int cells = 15, cell = 10, size = 150;
};

inline int ClampZoom(int level) { return std::clamp(level, 0, kZoomCount - 1); }

inline Loupe LoupeFor(int level, unsigned dpi) {
  Loupe l;
  l.cells = kZooms[ClampZoom(level)];
  const int want = (int)((long long)kLoupeCss * (dpi ? dpi : 96) / 96);
  l.cell = std::max(2, (want + l.cells / 2) / l.cells);
  l.size = l.cells * l.cell;
  return l;
}

constexpr uint32_t kOffScreen = 0x2A2E36, kOffScreen2 = 0x1B1E25;  // cells past the screen's edge
constexpr uint32_t kGridTone = 0x808080;

// Fills `out` (l.size x l.size) with the pixels around (x, y) of `src` (w x h), a grid between
// cells when they are big enough, and a frame around the center cell (dark on light colors).
inline void RenderLoupe(const uint32_t* src, int w, int h, int x, int y, const Loupe& l, uint32_t* out) {
  const int half = l.cells / 2;
  const bool grid = l.cell >= 6;
  for (int cy = 0; cy < l.cells; cy++)
    for (int cx = 0; cx < l.cells; cx++) {
      const int sx = x - half + cx, sy = y - half + cy;
      const bool in = sx >= 0 && sy >= 0 && sx < w && sy < h;
      const uint32_t c = in ? src[(size_t)sy * w + sx] & 0xFFFFFF : ((cx + cy) & 1 ? kOffScreen : kOffScreen2);
      const uint32_t line = grid ? Mix(c, kGridTone, 72) : c;
      for (int py = 0; py < l.cell; py++) {
        uint32_t* row = out + (size_t)(cy * l.cell + py) * l.size + cx * l.cell;
        for (int pxl = 0; pxl < l.cell; pxl++) row[pxl] = grid && (pxl == l.cell - 1 || py == l.cell - 1) ? line : c;
      }
    }
  const int x0 = half * l.cell - 1, x1 = (half + 1) * l.cell;
  const uint32_t center = x >= 0 && y >= 0 && x < w && y < h ? src[(size_t)y * w + x] & 0xFFFFFF : kOffScreen;
  const uint32_t ink = IsLight(center) ? 0x000000 : 0xFFFFFF;
  for (int t = 0; t < 2; t++) {
    const int a = x0 + t, b = x1 - t;
    for (int i = a; i <= b; i++) {
      if (a < 0 || b >= l.size || i < 0 || i >= l.size) continue;
      out[(size_t)a * l.size + i] = out[(size_t)b * l.size + i] = ink;
      out[(size_t)i * l.size + a] = out[(size_t)i * l.size + b] = ink;
    }
  }
}

struct Box {
  int left = 0, top = 0, right = 0, bottom = 0;
};

// Where a w x h block goes for a pointer at (x, y): below right by `gap`, flipped where it would
// leave `area`, and kept inside it as far as it fits.
inline Box Place(int x, int y, int w, int h, int gap, Box area) {
  int left = x + gap, top = y + gap;
  if (left + w > area.right) left = x - gap - w;
  if (top + h > area.bottom) top = y - gap - h;
  left = std::max(area.left, std::min(left, area.right - w));
  top = std::max(area.top, std::min(top, area.bottom - h));
  return {left, top, left + w, top + h};
}

}  // namespace core

namespace core {
// A made-up screen for tests (--data): light gray, a dark box from (100, 150) to (299, 249), a
// white panel from (400, 100) to (549, 349) with a 1-px line at x 470.
inline std::vector<uint32_t> FakeScreen(int w, int h) {
  std::vector<uint32_t> px((size_t)w * h, 0xF0F0F0);
  const auto fill = [&](int l, int t, int r, int b, uint32_t c) {
    for (int y = std::max(t, 0); y <= std::min(b, h - 1); y++)
      for (int x = std::max(l, 0); x <= std::min(r, w - 1); x++) px[(size_t)y * w + x] = c;
  };
  fill(100, 150, 299, 249, 0x202020);
  fill(400, 100, 549, 349, 0xFFFFFF);
  fill(470, 100, 470, 349, 0x3366CC);
  return px;
}
}  // namespace core
