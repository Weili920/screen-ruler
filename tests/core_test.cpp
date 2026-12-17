// Tests of src/core.h. Run from the repo root: powershell -ExecutionPolicy Bypass -File build.ps1 -Test
#include <cstdio>

#include "core.h"

static int g_fail = 0, g_pass = 0;

#define CHECK(...)                                                      \
  do {                                                                  \
    if (__VA_ARGS__) {                                                  \
      g_pass++;                                                         \
    } else {                                                            \
      g_fail++;                                                         \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
    }                                                                   \
  } while (0)

using namespace core;

// A 40 x 30 picture: white, with a dark box from (10, 5) to (29, 19) and a pale-gray stripe at
// x 34-35 (close to white: within a tolerance of 10, not of 3).
static std::vector<uint32_t> Picture() {
  std::vector<uint32_t> px(40 * 30, 0xFFFFFF);
  for (int y = 5; y <= 19; y++)
    for (int x = 10; x <= 29; x++) px[y * 40 + x] = 0x202020;
  for (int y = 0; y < 30; y++) px[y * 40 + 34] = px[y * 40 + 35] = 0xF8F8F8;
  return px;
}

static void SettingsFile() {
  const Settings d = LoadSettings("");
  CHECK(d.lang == "auto" && d.mode == "bounds" && d.tolerance == 10 && d.zoom == 2 && d.loupe && !d.trayTip);
  CHECK(LoadSettings("mode=cross").mode == "cross" && LoadSettings("mode=circle").mode == "bounds");
  CHECK(LoadSettings("tolerance=64").tolerance == 64 && LoadSettings("tolerance=65").tolerance == 10 && LoadSettings("zoom=6").zoom == 6 &&
        LoadSettings("zoom=7").zoom == 2);
  CHECK(!LoadSettings("loupe=0").loupe);
  Settings s;
  s.lang = "zh-TW", s.mode = "vertical", s.tolerance = 0, s.zoom = 5, s.loupe = false, s.trayTip = true;
  const Settings r = LoadSettings(SaveSettings(s));
  CHECK(r.lang == "zh-TW" && r.mode == "vertical" && r.tolerance == 0 && r.zoom == 5 && !r.loupe && r.trayTip);
  CHECK(SettingsJson(s) == "{\"lang\":\"zh-TW\",\"mode\":\"vertical\",\"tolerance\":0,\"zoom\":5,\"loupe\":false}");
}

static void Edges() {
  const std::vector<uint32_t> px = Picture();
  // Inside the dark box: it reaches its edges.
  Cross c = CrossAt(px.data(), 40, 30, 15, 10, 10);
  CHECK(c.left == 10 && c.right == 29 && c.top == 5 && c.bottom == 19 && c.Width() == 20 && c.Height() == 15);
  // On white left of the box: from the picture's edge to just before the box.
  c = CrossAt(px.data(), 40, 30, 3, 10, 10);
  CHECK(c.left == 0 && c.right == 9 && c.top == 0 && c.bottom == 29);
  // Right of the box: the pale stripe is "the same" at 10, an edge at 3.
  c = CrossAt(px.data(), 40, 30, 32, 10, 10);
  CHECK(c.left == 30 && c.right == 39);
  c = CrossAt(px.data(), 40, 30, 32, 10, 3);
  CHECK(c.left == 30 && c.right == 33);
  CHECK(Reach(px.data(), 40, 30, 0, 0, -1, 0, 10) == 0 && Reach(px.data(), 40, 30, 39, 0, 1, 0, 10) == 39);
  CHECK(Reach(px.data(), 40, 30, 50, 0, 1, 0, 10) == 50);  // off the picture: nowhere to go
  CHECK(Near(0x102030, 0x1A2A3A, 10) && !Near(0x102030, 0x1B2030, 10) && Near(1, 1, 0));
  const Rect r = Span(30, 20, 10, 5, 40, 30);
  CHECK(r.left == 10 && r.top == 5 && r.right == 30 && r.bottom == 20 && r.Width() == 21 && r.Height() == 16);
  const Rect clip = Span(-5, -5, 100, 3, 40, 30);
  CHECK(clip.left == 0 && clip.top == 0 && clip.right == 39 && clip.bottom == 3);
  const Rect one = Span(7, 7, 7, 7, 40, 30);
  CHECK(one.Width() == 1 && one.Height() == 1);
}

static void Labels() {
  Label l = MakeLabel(120, 80, 100, "at");
  CHECK(l.main == "120 \xC3\x97 80 px" && l.scaled.empty() && l.copy == "120 \xC3\x97 80");
  l = MakeLabel(120, 80, 150, "at");
  CHECK(l.scaled == "80 \xC3\x97 53 at 150%");
  l = MakeLabel(301, 0, 125, "at");
  CHECK(l.main == "301 px" && l.copy == "301" && l.scaled == "241 at 125%");
  l = MakeLabel(0, 45, 200, "\xE7\x8F\xBE\xE5\x9C\xA8");
  CHECK(l.main == "45 px" && l.scaled == "23 \xE7\x8F\xBE\xE5\x9C\xA8 200%");
  CHECK(Logical(99, 150) == 66 && Logical(10, 0) == 10);
}

static void TheLoupe() {
  const Loupe l = LoupeFor(2, 96);
  CHECK(l.cells == 15 && l.cell == 10 && l.size == 150);
  CHECK(LoupeFor(6, 192).cells == 5 && LoupeFor(6, 192).size >= 290 && LoupeFor(-3, 96).cells == 31 && LoupeFor(99, 96).cells == 5);
  const std::vector<uint32_t> px = Picture();
  std::vector<uint32_t> out((size_t)l.size * l.size);
  RenderLoupe(px.data(), 40, 30, 10, 5, l, out.data());  // the box's top-left corner in the middle
  const auto at = [&](int cx, int cy) { return out[(size_t)(cy * l.cell + 3) * l.size + cx * l.cell + 3]; };
  CHECK(at(7, 7) == 0x202020 && at(6, 7) == 0xFFFFFF && at(7, 6) == 0xFFFFFF && at(8, 8) == 0x202020);
  RenderLoupe(px.data(), 40, 30, 0, 0, l, out.data());
  CHECK(at(0, 0) == kOffScreen || at(0, 0) == kOffScreen2);  // past the edge: a checkerboard
  const Box area{0, 0, 1920, 1080};
  const Box b = Place(100, 100, 200, 250, 20, area);
  CHECK(b.left == 120 && b.top == 120);
  const Box flipped = Place(1900, 1070, 200, 250, 20, area);
  CHECK(flipped.left == 1680 && flipped.top == 800);
}

int main() {
  SettingsFile();
  Edges();
  Labels();
  TheLoupe();
  std::printf("core: %d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
