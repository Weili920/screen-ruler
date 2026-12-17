// The measuring window: over every monitor, a still picture of the screen; the pointer measures
// what is under it. Box (drag a rectangle), Cross (how far the color under the pointer reaches
// left, right, up and down), Horizontal and Vertical (one of those lines). A loupe by the
// pointer, the measurement in a label, a click copies it. tests/ruler_test.cpp drives it with
// posted messages on a desktop of its own.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellscalingapi.h>

#include <functional>
#include <string>
#include <vector>

#include "core.h"

namespace ruler {

constexpr wchar_t kClass[] = L"Weili920.ScreenRuler.Overlay";
constexpr COLORREF kLine = RGB(255, 64, 160), kLabelBg = RGB(27, 30, 37), kLabelLine = RGB(58, 63, 74), kInk = RGB(240, 242, 246),
                   kMuted = RGB(150, 156, 168), kGood = RGB(60, 207, 158);
const char* const kModes[] = {"bounds", "cross", "horizontal", "vertical"};

struct Words {
  std::wstring modes[4];  // Box, Cross, Horizontal, Vertical
  std::wstring help;      // the keys, under the mode names
  std::string at;         // "at" in "80 × 53 at 150%"
  std::wstring copied;
};

struct Options {
  std::string mode = "bounds";
  int tolerance = 10, zoom = 2;
  bool loupe = true;
  bool show = true;  // false (tests): the window is made but never shown
};

struct State {
  HWND hwnd = nullptr;
  std::vector<uint32_t> px;  // the screen, 0x00RRGGBB, top row first
  int w = 0, h = 0, x0 = 0, y0 = 0;  // its size and where it is on the screen
  HDC shot = nullptr, back = nullptr;
  HBITMAP shotBmp = nullptr, backBmp = nullptr;
  HGDIOBJ shotOld = nullptr, backOld = nullptr;
  HFONT bigFont = nullptr, smallFont = nullptr;
  UINT fontDpi = 0;
  Options opt;
  Words words;
  int mode = 0;
  POINT at{-1, -1};        // the pointer, in the picture's pixels
  bool dragging = false, boxDone = false;
  POINT a{}, b{};          // the box's corners
  bool copied = false;     // "Copied" shows until the pointer moves
  bool active = false;     // it has been the active window
  std::function<void(const std::string&)> copy;
  std::function<void()> closed, changed;
};
inline State& S() {
  static State s;
  return s;
}

inline int Scale(int v, UINT dpi) { return MulDiv(v, dpi, 96); }

inline UINT DpiAt(POINT p) {
  const State& s = S();
  HMONITOR mon = MonitorFromPoint({s.x0 + p.x, s.y0 + p.y}, MONITOR_DEFAULTTONEAREST);
  UINT dx = 96, dy = 96;
  if (FAILED(GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy))) dx = 96;
  return dx;
}

// The monitor under the pointer, in the picture's pixels.
inline core::Box AreaAt(POINT p) {
  const State& s = S();
  core::Box area{0, 0, s.w, s.h};
  MONITORINFO mi{sizeof mi};
  if (GetMonitorInfoW(MonitorFromPoint({s.x0 + p.x, s.y0 + p.y}, MONITOR_DEFAULTTONEAREST), &mi)) {
    const core::Box m{std::max<int>(mi.rcMonitor.left - s.x0, 0), std::max<int>(mi.rcMonitor.top - s.y0, 0),
                      std::min<int>(mi.rcMonitor.right - s.x0, s.w), std::min<int>(mi.rcMonitor.bottom - s.y0, s.h)};
    if (m.right > m.left && m.bottom > m.top) area = m;
  }
  return area;
}

// What is measured now, in the picture's pixels.
struct Measure {
  bool any = false;
  core::Rect box;      // Box: the rectangle; Cross/lines: the span (one row or column for lines)
  core::Cross cross;   // Cross, Horizontal, Vertical
  int w = 0, h = 0;    // what the label says (0: that side isn't measured)
};
inline Measure Current() {
  State& s = S();
  Measure m;
  if (s.at.x < 0 || s.at.y < 0 || s.at.x >= s.w || s.at.y >= s.h) return m;
  if (s.mode == 0) {
    if (!s.dragging && !s.boxDone) return m;
    m.box = core::Span(s.a.x, s.a.y, s.b.x, s.b.y, s.w, s.h);
    m.any = m.box.right >= m.box.left && m.box.bottom >= m.box.top;
    m.w = m.box.Width(), m.h = m.box.Height();
    return m;
  }
  m.cross = core::CrossAt(s.px.data(), s.w, s.h, s.at.x, s.at.y, s.opt.tolerance);
  m.any = true;
  if (s.mode != 3) m.w = m.cross.Width();
  if (s.mode != 2) m.h = m.cross.Height();
  return m;
}

inline core::Label LabelNow() {
  const Measure m = Current();
  if (!m.any) return {};
  const POINT p = S().mode == 0 ? S().b : S().at;
  return core::MakeLabel(m.w, m.h, (int)(DpiAt(p) * 100 / 96), S().words.at.c_str());
}

inline std::wstring Wide(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

inline void Box(HDC dc, int l, int t, int r, int b, COLORREF c) {
  const RECT rc{l, t, r, b};
  HBRUSH br = CreateSolidBrush(c);
  FillRect(dc, &rc, br);
  DeleteObject(br);
}

inline void Fonts(UINT dpi) {
  State& s = S();
  if (s.fontDpi == dpi && s.bigFont) return;
  if (s.bigFont) DeleteObject(s.bigFont);
  if (s.smallFont) DeleteObject(s.smallFont);
  s.bigFont = CreateFontW(-Scale(16, dpi), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  s.smallFont = CreateFontW(-Scale(12, dpi), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  s.fontDpi = dpi;
}

inline SIZE TextSize(HDC dc, HFONT f, const std::wstring& t) {
  HGDIOBJ old = SelectObject(dc, f);
  SIZE sz{};
  GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
  SelectObject(dc, old);
  return sz;
}

inline void Text(HDC dc, HFONT f, COLORREF c, int x, int y, const std::wstring& t) {
  HGDIOBJ old = SelectObject(dc, f);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, c);
  TextOutW(dc, x, y, t.c_str(), (int)t.size());
  SelectObject(dc, old);
}

// The lines and the box, then the mode bar, then the loupe and label: all over the picture in
// `dc`, whose (0, 0) is the picture's (0, 0).
inline void DrawOver(HDC dc) {
  State& s = S();
  const Measure m = Current();
  const POINT p = s.at;
  const UINT dpi = DpiAt(p.x >= 0 ? p : POINT{0, 0});
  Fonts(dpi);
  if (m.any) {
    if (s.mode == 0) {  // a frame just outside the box
      const core::Rect r = m.box;
      Box(dc, r.left - 1, r.top - 1, r.right + 2, r.top, kLine);
      Box(dc, r.left - 1, r.bottom + 1, r.right + 2, r.bottom + 2, kLine);
      Box(dc, r.left - 1, r.top, r.left, r.bottom + 1, kLine);
      Box(dc, r.right + 1, r.top, r.right + 2, r.bottom + 1, kLine);
    } else {
      const core::Cross c = m.cross;
      const int tick = Scale(4, dpi);
      if (s.mode != 3) {  // horizontal: through the pointer's row, ticks at the ends
        Box(dc, c.left, p.y, c.right + 1, p.y + 1, kLine);
        Box(dc, c.left, p.y - tick, c.left + 1, p.y + tick + 1, kLine);
        Box(dc, c.right, p.y - tick, c.right + 1, p.y + tick + 1, kLine);
      }
      if (s.mode != 2) {
        Box(dc, p.x, c.top, p.x + 1, c.bottom + 1, kLine);
        Box(dc, p.x - tick, c.top, p.x + tick + 1, c.top + 1, kLine);
        Box(dc, p.x - tick, c.bottom, p.x + tick + 1, c.bottom + 1, kLine);
      }
    }
  }
  // The mode bar, at the top of the monitor under the pointer.
  {
    const core::Box area = AreaAt(p.x >= 0 ? p : POINT{0, 0});
    const int pad = Scale(8, dpi), gap = Scale(14, dpi);
    int width = pad;
    std::vector<SIZE> sizes;
    for (int i = 0; i < 4; i++) sizes.push_back(TextSize(dc, s.bigFont, std::to_wstring(i + 1) + L" " + s.words.modes[i])), width += sizes.back().cx + gap;
    const SIZE help = TextSize(dc, s.smallFont, s.words.help);
    width = std::max<int>(width - gap + pad, help.cx + 2 * pad);
    const int hgt = sizes[0].cy + help.cy + pad * 2 + Scale(2, dpi);
    const int left = (area.left + area.right - width) / 2, top = area.top + Scale(16, dpi);
    Box(dc, left, top, left + width, top + hgt, kLabelLine);
    Box(dc, left + 1, top + 1, left + width - 1, top + hgt - 1, kLabelBg);
    int x = left + pad;
    for (int i = 0; i < 4; i++) {
      Text(dc, s.bigFont, i == s.mode ? kLine : kMuted, x, top + pad, std::to_wstring(i + 1) + L" " + s.words.modes[i]);
      x += sizes[i].cx + gap;
    }
    Text(dc, s.smallFont, kMuted, left + pad, top + pad + sizes[0].cy + Scale(2, dpi), s.words.help);
  }
  if (p.x < 0) return;
  // The loupe (if on) with the label under it, by the pointer.
  const core::Label label = LabelNow();
  // The measurement (or where the pointer is), and under it the size at 100% or "Copied".
  const std::wstring main = Wide(label.main.empty() ? std::to_string(p.x) + ", " + std::to_string(p.y) : label.main);
  const std::wstring scaled = s.copied ? s.words.copied : Wide(label.scaled);
  const core::Loupe l = core::LoupeFor(s.opt.zoom, dpi);
  const int pad = Scale(7, dpi), gap = Scale(6, dpi);
  const SIZE ms = TextSize(dc, s.bigFont, main), ss = scaled.empty() ? SIZE{0, 0} : TextSize(dc, s.smallFont, scaled);
  const int labelW = std::max<int>(std::max(ms.cx, ss.cx) + 2 * pad, s.opt.loupe ? l.size + 4 : 0);
  const int labelH = ms.cy + (scaled.empty() ? 0 : ss.cy) + 2 * pad;
  const int loupeH = s.opt.loupe ? l.size + 4 + gap : 0;
  const core::Box block = core::Place(p.x, p.y, labelW, loupeH + labelH, Scale(22, dpi), AreaAt(p));
  if (s.opt.loupe) {
    const int x = block.left, y = block.top;
    Box(dc, x, y, x + l.size + 4, y + l.size + 4, kLabelBg);
    Box(dc, x + 1, y + 1, x + l.size + 3, y + l.size + 3, kInk);
    std::vector<uint32_t> out((size_t)l.size * l.size);
    core::RenderLoupe(s.px.data(), s.w, s.h, p.x, p.y, l, out.data());
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), l.size, -l.size, 1, 32, BI_RGB};
    SetDIBitsToDevice(dc, x + 2, y + 2, l.size, l.size, 0, 0, 0, l.size, out.data(), &bi, DIB_RGB_COLORS);
  }
  const int ty = block.top + loupeH;
  Box(dc, block.left, ty, block.left + labelW, ty + labelH, kLabelLine);
  Box(dc, block.left + 1, ty + 1, block.left + labelW - 1, ty + labelH - 1, kLabelBg);
  Text(dc, s.bigFont, kInk, block.left + pad, ty + pad, main);
  if (!scaled.empty()) Text(dc, s.smallFont, s.copied ? kGood : kMuted, block.left + pad, ty + pad + ms.cy, scaled);
}

// The whole picture with what's drawn over it, into `dc` (the window, or a bitmap for tests).
inline void Paint(HDC dc) {
  State& s = S();
  BitBlt(s.back, 0, 0, s.w, s.h, s.shot, 0, 0, SRCCOPY);
  DrawOver(s.back);
  BitBlt(dc, 0, 0, s.w, s.h, s.back, 0, 0, SRCCOPY);
}

inline void Changed() {
  State& s = S();
  if (s.hwnd) InvalidateRect(s.hwnd, nullptr, FALSE);
  if (s.changed) s.changed();
}

inline void CopyNow() {
  State& s = S();
  const core::Label l = LabelNow();
  if (l.copy.empty() || !s.copy) return;
  s.copy(l.copy);
  s.copied = true;
  Changed();
}

inline void Free() {
  State& s = S();
  if (s.shot) SelectObject(s.shot, s.shotOld), DeleteDC(s.shot);
  if (s.back) SelectObject(s.back, s.backOld), DeleteDC(s.back);
  if (s.shotBmp) DeleteObject(s.shotBmp);
  if (s.backBmp) DeleteObject(s.backBmp);
  if (s.bigFont) DeleteObject(s.bigFont);
  if (s.smallFont) DeleteObject(s.smallFont);
}

inline void Close() {
  State& s = S();
  if (!s.hwnd) return;
  HWND h = s.hwnd;
  auto closed = std::move(s.closed);
  s.hwnd = nullptr;
  DestroyWindow(h);
  Free();
  s = State{};
  if (closed) closed();
}

inline LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  State& s = S();
  switch (m) {
    case WM_SETCURSOR:
      SetCursor(LoadCursorW(nullptr, IDC_CROSS));
      return TRUE;
    case WM_MOUSEMOVE:
      s.at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      if (s.dragging) s.b = s.at;
      s.copied = false;
      Changed();
      return 0;
    case WM_LBUTTONDOWN:
      s.at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      if (s.mode == 0) {
        s.dragging = true, s.boxDone = false, s.a = s.b = s.at;
        SetCapture(h);
        Changed();
      } else {
        CopyNow();
      }
      return 0;
    case WM_LBUTTONUP:
      if (s.dragging) {
        s.at = s.b = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        s.dragging = false, s.boxDone = true;
        ReleaseCapture();
        CopyNow();
        Changed();
      }
      return 0;
    case WM_MOUSEWHEEL:
      s.opt.zoom = core::ClampZoom(s.opt.zoom + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 1 : -1));
      Changed();
      return 0;
    case WM_RBUTTONUP:
      Close();
      return 0;
    case WM_KEYDOWN:
      if (w == VK_ESCAPE) return Close(), 0;
      if (w >= '1' && w <= '4') s.mode = (int)(w - '1'), s.boxDone = s.dragging = false;
      else if (w == VK_SPACE || w == VK_TAB) s.mode = (s.mode + 1) % 4, s.boxDone = s.dragging = false;
      else if (w == 'L') s.opt.loupe = !s.opt.loupe;
      else if (w == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) return CopyNow(), 0;
      else return 0;
      s.copied = false;
      Changed();
      return 0;
    case WM_ACTIVATE:  // switched away: close, so nothing is left over the screen
      if (LOWORD(w) != WA_INACTIVE) s.active = true;
      else if (s.active && s.opt.show && s.hwnd) Close();
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      Paint(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_PRINTCLIENT:
      Paint(reinterpret_cast<HDC>(w));
      return 0;
    case WM_ERASEBKGND:
      return 1;
  }
  return DefWindowProcW(h, m, w, l);
}

inline HDC MakeDc(int w, int h, const uint32_t* px, HBITMAP& bmp, HGDIOBJ& old) {
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
  void* bits = nullptr;
  HDC screen = GetDC(nullptr);
  bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HDC dc = CreateCompatibleDC(screen);
  ReleaseDC(nullptr, screen);
  if (bmp && bits && px) memcpy(bits, px, (size_t)w * h * 4);
  if (dc && bmp) old = SelectObject(dc, bmp);
  return dc;
}

// Starts measuring over `px` (w x h, the screen from (x0, y0)). False if it couldn't.
inline bool Show(HINSTANCE inst, std::vector<uint32_t> px, int w, int h, int x0, int y0, const Options& opt, const Words& words,
                 std::function<void(const std::string&)> copy, std::function<void()> closed, std::function<void()> changed = nullptr) {
  State& s = S();
  if (s.hwnd || w <= 0 || h <= 0 || px.size() < (size_t)w * h) return false;
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = kClass;
    registered = RegisterClassExW(&wc) != 0;
  }
  s.px = std::move(px);
  s.w = w, s.h = h, s.x0 = x0, s.y0 = y0;
  s.opt = opt;
  s.words = words;
  s.mode = 0;
  for (int i = 0; i < 4; i++)
    if (opt.mode == kModes[i]) s.mode = i;
  s.copy = std::move(copy), s.closed = std::move(closed), s.changed = std::move(changed);
  s.shot = MakeDc(w, h, s.px.data(), s.shotBmp, s.shotOld);
  s.back = MakeDc(w, h, nullptr, s.backBmp, s.backOld);
  s.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP, x0, y0, w, h, nullptr, nullptr, inst, nullptr);
  if (!s.hwnd || !s.shotOld || !s.backOld) {
    if (s.hwnd) DestroyWindow(s.hwnd);
    Free();
    s = State{};
    return false;
  }
  POINT cur;
  if (GetCursorPos(&cur)) s.at = {cur.x - x0, cur.y - y0};
  if (opt.show) {
    ShowWindow(s.hwnd, SW_SHOW);
    SetForegroundWindow(s.hwnd);
    SetFocus(s.hwnd);
  }
  Changed();
  return true;
}

inline HWND Window() { return S().hwnd; }

// The window's picture as it would show: w x h, 0x00RRGGBB (tests).
inline std::vector<uint32_t> Snapshot() {
  State& s = S();
  std::vector<uint32_t> out;
  if (!s.hwnd) return out;
  HBITMAP bmp = nullptr;
  HGDIOBJ old = nullptr;
  HDC dc = MakeDc(s.w, s.h, nullptr, bmp, old);
  SendMessageW(s.hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
  out.resize((size_t)s.w * s.h);
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), s.w, -s.h, 1, 32, BI_RGB};
  SelectObject(dc, old);
  GetDIBits(dc, bmp, 0, s.h, out.data(), &bi, DIB_RGB_COLORS);
  for (auto& v : out) v &= 0xFFFFFF;
  DeleteDC(dc);
  DeleteObject(bmp);
  return out;
}

}  // namespace ruler
