// Screen Ruler (螢幕尺規): measures on-screen distances in pixels, with a loupe. Ctrl+Alt+M (or
// the tray icon) freezes the screen in a window over every monitor (ruler.h); the settings window
// is src/ui.html in WebView2. Logic that can be tested without Windows goes in core.h.
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>
#include <string>

#include "WebView2.h"
#include "core.h"
#include "ruler.h"
#include "version.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClass[] = L"Weili920.ScreenRuler";
constexpr wchar_t kMutex[] = L"Local\\Weili920.ScreenRuler";
constexpr wchar_t kDataName[] = L"ScreenRuler";  // %LOCALAPPDATA%\ScreenRuler
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"ScreenRuler";
constexpr COLORREF kBg = RGB(15, 17, 22);  // the page's background (--bg): no white flash
constexpr int kUiResource = 2;             // res/app.rc
// Client sizes in CSS pixels: on first opening, and the smallest the page lays out well in.
constexpr int kStartW = 600, kStartH = 680, kMinW = 460, kMinH = 480;
constexpr int kFakeW = 640, kFakeH = 400;  // tests: the made-up screen

constexpr UINT WM_APP_RUN = WM_APP + 1;   // lParam: a std::function<void()>* to run on the UI thread
constexpr UINT WM_APP_SHOW = WM_APP + 2;  // another copy was started: show this one instead
constexpr UINT WM_APP_TRAY = WM_APP + 3;  // the tray icon's events
constexpr UINT WM_APP_SNAP = WM_APP + 9;  // tests (--data): write the measuring window's picture to ruler.bmp
constexpr UINT kTrayId = 1, kHotkeyId = 1;
constexpr UINT_PTR kCaptureTimer = 1;     // the window is hidden: copy the screen now
enum Menu : UINT { kMenuMeasure = 1, kMenuOpen, kMenuQuit };

// What this file says itself, in each UI language (src/ui.html's WORDS has the page's).
struct Words {
  const char* lang;  // as the page names it
  const wchar_t *appName, *needRuntime, *noWebView, *tip, *menuMeasure, *menuOpen, *menuQuit, *hereTitle, *hereText;
  const wchar_t *modes[4], *help, *copied;
  const char* at;
};
constexpr Words kEnglish{"en",
                         L"Screen Ruler",
                         L"Screen Ruler needs the Microsoft Edge WebView2 Runtime (built into Windows 11). Install it, then open Screen Ruler again.",
                         L"WebView2 couldn't start.",
                         L"Screen Ruler: Ctrl+Alt+M to measure",
                         L"Measure\tCtrl+Alt+M",
                         L"Open Screen Ruler",
                         L"Quit",
                         L"Screen Ruler is still here",
                         L"Press Ctrl+Alt+M or click its icon in the notification area to measure.",
                         {L"Box", L"Cross", L"Horizontal", L"Vertical"},
                         L"Drag a box or point at something  ·  1–4 or Space: mode  ·  Wheel: zoom  ·  L: loupe  ·  Click: copy  ·  Esc: close",
                         L"Copied",
                         "at"};
constexpr Words kChinese{"zh-TW",
                         L"螢幕尺規",
                         L"這個程式需要 Microsoft Edge WebView2 Runtime（Windows 11 已內建）。請先安裝，再重新開啟。",
                         L"WebView2 無法啟動。",
                         L"螢幕尺規：按 Ctrl+Alt+M 開始量",
                         L"開始量\tCtrl+Alt+M",
                         L"開啟螢幕尺規",
                         L"結束",
                         L"螢幕尺規還在執行",
                         L"按 Ctrl+Alt+M 或點通知區域的圖示就能開始量。",
                         {L"方框", L"十字", L"水平", L"垂直"},
                         L"拖曳框選或指著要量的東西  ·  1–4 或空白鍵：模式  ·  滾輪：放大  ·  L：放大鏡  ·  按一下：複製  ·  Esc：關閉",
                         L"已複製",
                         "\xE5\x9C\xA8\xE7\xB8\xAE\xE6\x94\xBE"};  // 在縮放

HINSTANCE g_inst = nullptr;
HWND g_hwnd = nullptr;
HICON g_iconBig = nullptr, g_iconSmall = nullptr;
NOTIFYICONDATAW g_nid{};
std::wstring g_dir;      // DataDir(), or --data
bool g_test = false;     // --data: a made-up screen, the measuring window never shown, files instead (see PLAN)
bool g_showMax = false;  // the window was maximized when it was last closed
bool g_hotkeyOk = false;
bool g_backAfter = false;  // the window was open when measuring started: show it again after
core::Settings g_cfg;
const Words* g_words = &kEnglish;
ComPtr<ICoreWebView2Controller> g_ctl;
ComPtr<ICoreWebView2> g_view;

void Fatal(const wchar_t* msg) { MessageBoxW(g_hwnd, msg, g_words->appName, MB_ICONERROR); }

int Scale(int css, UINT dpi) { return MulDiv(css, dpi, 96); }

std::wstring Wide(std::string_view s) {
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(len, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), len);
  return w;
}

std::string Utf8(std::wstring_view w) {
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), len, nullptr, nullptr);
  return s;
}

std::wstring Fill(const wchar_t* s, const std::wstring& a) {
  std::wstring o = s;
  const size_t at = o.find(L"%s");
  if (at != std::wstring::npos) o.replace(at, 2, a);
  return o;
}

// Runs `f` on the UI thread after the current message (a WebView2 event) returns: dialogs and
// ShellExecute inside a WebView2 callback can hang.
void Defer(std::function<void()> f) {
  auto* p = new std::function<void()>(std::move(f));
  if (!PostMessageW(g_hwnd, WM_APP_RUN, 0, reinterpret_cast<LPARAM>(p))) delete p;
}

// The UI language Windows asks for: the top of the user's preferred languages (not the display
// language). Traditional Chinese for zh-Hant, zh-TW, zh-HK and zh-MO; English for anything else.
const Words& WindowsWords() {
  constexpr wchar_t kKey[] = L"Control Panel\\International\\User Profile";
  std::wstring top;
  DWORD size = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS &&
      size) {
    std::wstring list(size / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, list.data(), &size) ==
        ERROR_SUCCESS)
      top = list.c_str();  // the first of the list
  }
  if (top.empty()) {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) top = name;
  }
  const auto has = [&](const wchar_t* part) { return top.find(part) != std::wstring::npos; };
  const bool zh = top.rfind(L"zh", 0) == 0 && (top.size() == 2 || top[2] == L'-');
  return zh && !has(L"Hans") && (has(L"Hant") || has(L"-TW") || has(L"-HK") || has(L"-MO")) ? kChinese : kEnglish;
}

const Words& WordsFor(const std::string& setting) {
  if (setting == kEnglish.lang) return kEnglish;
  if (setting == kChinese.lang) return kChinese;
  return WindowsWords();
}

// ---------- files ----------
std::wstring DataDir() {
  PWSTR base = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) dir = std::wstring(base) + L"\\" + kDataName;
  CoTaskMemFree(base);
  return dir;
}

std::string ReadAll(const std::wstring& path) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return {};
  std::string s;
  LARGE_INTEGER size;
  if (GetFileSizeEx(f, &size) && size.QuadPart < (1 << 24)) {
    s.resize((size_t)size.QuadPart);
    DWORD got = 0;
    if (!ReadFile(f, s.data(), (DWORD)s.size(), &got, nullptr) || got != s.size()) s.clear();
  }
  CloseHandle(f);
  return s;
}

// Writes through a temporary file, so the old file stays whole if this fails halfway.
// COPY_ALLOWED: started from inside an MSIX app (such as the Claude app), %LOCALAPPDATA% is
// redirected and a plain move fails with ERROR_NOT_SAME_DEVICE.
bool SaveData(const wchar_t* name, const void* data, size_t n) {
  if (g_dir.empty()) return false;
  CreateDirectoryW(g_dir.c_str(), nullptr);
  const std::wstring path = g_dir + L"\\" + name, tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  const bool ok = WriteFile(f, data, (DWORD)n, &put, nullptr) && put == n;
  CloseHandle(f);
  for (int i = 0; ok && i < 10; i++) {  // another program may have the file open for a moment
    if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) return true;
    Sleep(15);
  }
  DeleteFileW(tmp.c_str());
  return false;
}

void SaveCfg() {
  const std::string s = core::SaveSettings(g_cfg);
  SaveData(L"settings.txt", s.data(), s.size());
}

void SavePlacement() {
  WINDOWPLACEMENT wp{sizeof wp};
  if (GetWindowPlacement(g_hwnd, &wp)) SaveData(L"window.bin", &wp, sizeof wp);
}

// ---------- start with Windows ----------
// Under --data the Run key is left alone: run.txt holds what would be there.
bool Autostart() {
  if (g_test) return !ReadAll(g_dir + L"\\run.txt").empty();
  return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

// Starts this exe, in the tray only, when the user signs in to Windows.
bool SetAutostart(bool on) {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --tray";
  if (g_test) {
    const std::string s = on ? Utf8(cmd) : std::string();
    return SaveData(L"run.txt", s.data(), s.size());
  }
  if (!on) {
    const LSTATUS s = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
    return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND;
  }
  return RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) ==
         ERROR_SUCCESS;
}

// ---------- the page ----------
void PostJson(const std::string& json) {
  if (g_view) g_view->PostWebMessageAsJson(Wide(json).c_str());
}

void SendBoot() {
  PostJson("{\"t\":\"boot\",\"ui\":\"" + std::string(g_words->lang) + "\",\"version\":\"" APP_VERSION "\",\"settings\":" +
           core::SettingsJson(g_cfg) + ",\"hotkey\":" + (g_hotkeyOk ? "true" : "false") + ",\"autostart\":" + (Autostart() ? "true" : "false") +
           ",\"test\":" + (g_test ? "true" : "false") + "}");
}

void Toast(const char* key) { PostJson(std::string("{\"t\":\"toast\",\"key\":\"") + key + "\"}"); }

// ---------- tray ----------
void TrayAdd() {
  g_nid = {sizeof g_nid};
  g_nid.hWnd = g_hwnd;
  g_nid.uID = kTrayId;
  g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  g_nid.uCallbackMessage = WM_APP_TRAY;
  g_nid.hIcon = g_iconSmall;
  wcsncpy_s(g_nid.szTip, g_words->tip, _TRUNCATE);
  Shell_NotifyIconW(NIM_ADD, &g_nid);
  g_nid.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
}

void TrayUpdate() {
  wcsncpy_s(g_nid.szTip, g_words->tip, _TRUNCATE);
  g_nid.uFlags = NIF_TIP | NIF_SHOWTIP;
  Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void Notify(const std::wstring& title, const std::wstring& text) {
  NOTIFYICONDATAW n = g_nid;
  n.uFlags = NIF_INFO;
  n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
  n.hBalloonIcon = g_iconBig;
  wcsncpy_s(n.szInfoTitle, title.c_str(), _TRUNCATE);
  wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ---------- the main window ----------
void ShowMain() {
  if (!IsWindowVisible(g_hwnd)) {
    ShowWindow(g_hwnd, g_showMax ? SW_SHOWMAXIMIZED : SW_SHOW);
    g_showMax = false;
  }
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
  if (g_ctl) {
    g_ctl->put_IsVisible(TRUE);
    g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
  }
}

// Closing the window: it goes to the tray, where Ctrl+Alt+M still works. The first time, a note.
void HideMain() {
  if (!IsWindowVisible(g_hwnd)) return;
  SavePlacement();
  ShowWindow(g_hwnd, SW_HIDE);
  if (g_ctl) g_ctl->put_IsVisible(FALSE);
  if (!g_cfg.trayTip && !g_test) {
    g_cfg.trayTip = true;
    SaveCfg();
    Notify(g_words->hereTitle, g_words->hereText);
  }
}

// ---------- measuring ----------
bool CopyText(const std::string& text) {
  if (g_test) return SaveData(L"copied.txt", text.data(), text.size());
  const std::wstring w = Wide(text);
  bool open = false;
  for (int i = 0; i < 10 && !(open = OpenClipboard(g_hwnd) != 0); i++) Sleep(20);
  if (!open) return false;
  bool ok = false;
  if (EmptyClipboard()) {
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t))) {
      if (void* p = GlobalLock(mem)) {
        std::memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(mem);
        ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
      }
      if (!ok) GlobalFree(mem);
    }
  }
  CloseClipboard();
  return ok;
}

// Every monitor, in physical pixels (0x00RRGGBB); the top-left corner's screen position in x0, y0.
bool CaptureScreen(std::vector<uint32_t>& px, int& w, int& h, int& x0, int& y0) {
  x0 = GetSystemMetrics(SM_XVIRTUALSCREEN), y0 = GetSystemMetrics(SM_YVIRTUALSCREEN);
  w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (w <= 0 || h <= 0) return false;
  HDC screen = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(screen);
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  bool ok = false;
  if (bmp && bits) {
    HGDIOBJ old = SelectObject(mem, bmp);
    ok = BitBlt(mem, 0, 0, w, h, screen, x0, y0, SRCCOPY | CAPTUREBLT) != 0;
    GdiFlush();
    SelectObject(mem, old);
    if (ok) {
      px.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + (size_t)w * h);
      for (auto& v : px) v &= 0xFFFFFF;
    }
  }
  if (bmp) DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  return ok;
}

ruler::Words RulerWords() {
  ruler::Words w;
  for (int i = 0; i < 4; i++) w.modes[i] = g_words->modes[i];
  w.help = g_words->help;
  w.at = g_words->at;
  w.copied = g_words->copied;
  return w;
}

// Tests: what is measured now, as text.
void WriteMeasure() {
  const ruler::Measure m = ruler::Current();
  const core::Label l = ruler::LabelNow();
  const std::string s = std::string("open=") + (ruler::Window() ? "1" : "0") + "\nmode=" +
                        (ruler::Window() ? ruler::kModes[ruler::S().mode] : "") + "\nat=" + std::to_string(ruler::S().at.x) + "," +
                        std::to_string(ruler::S().at.y) + "\nw=" + std::to_string(m.w) + "\nh=" + std::to_string(m.h) + "\nlabel=" + l.main +
                        "\nzoom=" + std::to_string(ruler::S().opt.zoom) + "\nloupe=" + (ruler::S().opt.loupe ? "1" : "0") + "\n";
  SaveData(L"measure.txt", s.data(), s.size());
}

void WriteSnapshot() {
  const std::vector<uint32_t> px = ruler::Snapshot();
  const int w = ruler::S().w, h = ruler::S().h;
  if (px.empty()) return;
  BITMAPFILEHEADER fh{0x4D42};
  BITMAPINFOHEADER ih{sizeof ih, w, -h, 1, 32, BI_RGB};
  fh.bfOffBits = sizeof fh + sizeof ih;
  fh.bfSize = fh.bfOffBits + (DWORD)(px.size() * 4);
  std::string f(reinterpret_cast<const char*>(&fh), sizeof fh);
  f.append(reinterpret_cast<const char*>(&ih), sizeof ih);
  f.append(reinterpret_cast<const char*>(px.data()), px.size() * 4);
  SaveData(L"ruler.bmp", f.data(), f.size());
}

// The measuring window closed: keep its mode, zoom and loupe for next time; bring the window back.
void Measured() {
  if (g_test) {
    const std::string s = "open=0\n";
    SaveData(L"measure.txt", s.data(), s.size());
  }
  if (g_backAfter) ShowMain();
  g_backAfter = false;
}

void OpenRuler(std::vector<uint32_t> px, int w, int h, int x0, int y0) {
  ruler::Options o;
  o.mode = g_cfg.mode, o.tolerance = g_cfg.tolerance, o.zoom = g_cfg.zoom, o.loupe = g_cfg.loupe, o.show = !g_test;
  const bool ok = ruler::Show(
      g_inst, std::move(px), w, h, x0, y0, o, RulerWords(), [](const std::string& t) { CopyText(t); },
      [] {
        // ruler::S() is cleared once this runs: the last state was saved by the change hook.
        Measured();
      },
      [] {
        if (!ruler::Window()) return;
        const auto& s = ruler::S();
        const std::string mode = ruler::kModes[s.mode];
        if (mode != g_cfg.mode || s.opt.zoom != g_cfg.zoom || s.opt.loupe != g_cfg.loupe) {
          g_cfg.mode = mode, g_cfg.zoom = s.opt.zoom, g_cfg.loupe = s.opt.loupe;
          SaveCfg();
          PostJson("{\"t\":\"settings\",\"settings\":" + core::SettingsJson(g_cfg) + "}");
        }
        if (g_test) WriteMeasure();
      });
  if (!ok) {
    Toast("measureFail");
    Measured();
  }
}

// Ctrl+Alt+M, the tray icon or the page's button: hide this window (it shouldn't be measured),
// copy the screen a moment later, and measure over it. Under --data: a made-up screen, at once.
void StartMeasure() {
  if (ruler::Window()) return;
  if (g_test) return OpenRuler(core::FakeScreen(kFakeW, kFakeH), kFakeW, kFakeH, 0, 0);
  g_backAfter = IsWindowVisible(g_hwnd) && !IsIconic(g_hwnd);
  if (g_backAfter) ShowWindow(g_hwnd, SW_HIDE);
  SetTimer(g_hwnd, kCaptureTimer, g_backAfter ? 200 : 30, nullptr);
}

void Capture() {
  std::vector<uint32_t> px;
  int w = 0, h = 0, x0 = 0, y0 = 0;
  if (!CaptureScreen(px, w, h, x0, y0)) {
    Toast("measureFail");
    return Measured();
  }
  OpenRuler(std::move(px), w, h, x0, y0);
}

void OnMenu(UINT cmd) {
  if (cmd == kMenuMeasure) StartMeasure();
  if (cmd == kMenuOpen) ShowMain();
  if (cmd == kMenuQuit) DestroyWindow(g_hwnd);
}

void TrayMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, kMenuMeasure, g_words->menuMeasure);
  AppendMenuW(m, MF_STRING, kMenuOpen, g_words->menuOpen);
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, kMenuQuit, g_words->menuQuit);
  SetMenuDefaultItem(m, kMenuMeasure, FALSE);
  SetForegroundWindow(g_hwnd);  // so the menu closes when the user clicks elsewhere
  const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
  const int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | align, x, y, g_hwnd, nullptr);
  PostMessageW(g_hwnd, WM_NULL, 0, 0);
  DestroyMenu(m);
  if (cmd > 0) OnMenu((UINT)cmd);
}

// ---------- page messages ----------
// Messages from the page, handled after the WebView2 event returns. A new verb: here and in the
// page's send() calls, and in docs/PLAN.md's message list.
void OnPage(const std::string& m) {
  const size_t colon = m.find(':');
  const std::string verb = m.substr(0, colon), arg = colon == std::string::npos ? "" : m.substr(colon + 1);
  if (verb == "ready") {
    SendBoot();
  } else if (verb == "lang") {
    g_cfg.lang = arg == "en" || arg == "zh-TW" ? arg : "auto";
    g_words = &WordsFor(g_cfg.lang);
    SaveCfg();
    SetWindowTextW(g_hwnd, g_words->appName);
    TrayUpdate();
    SendBoot();
  } else if (verb == "set") {  // set:<key>=<value>, as in settings.txt; the page already shows it
    const size_t eq = arg.find('=');
    const std::string k = eq == std::string::npos ? "" : arg.substr(0, eq);
    if (!k.empty() && k != "lang" && k != "trayTip" && core::SetValue(g_cfg, k, arg.substr(eq + 1))) SaveCfg();
  } else if (verb == "measure") {
    StartMeasure();
  } else if (verb == "autostart") {
    if (!SetAutostart(arg == "1")) Toast("autostartFail");
    PostJson(std::string("{\"t\":\"autostart\",\"on\":") + (Autostart() ? "true" : "false") + "}");
  } else if (verb == "hide") {
    HideMain();
  } else if (verb == "quit") {
    DestroyWindow(g_hwnd);
  }
}

HRESULT OnPageMessage(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) {
  LPWSTR raw = nullptr;
  if (FAILED(e->TryGetWebMessageAsString(&raw)) || !raw) return S_OK;
  std::string m = Utf8(raw);
  CoTaskMemFree(raw);
  Defer([m = std::move(m)] { OnPage(m); });
  return S_OK;
}

// Only text fields get a context menu (cut, copy, paste), as in a native app.
HRESULT OnContextMenu(ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* e) {
  ComPtr<ICoreWebView2ContextMenuTarget> target;
  BOOL editable = FALSE;
  if (SUCCEEDED(e->get_ContextMenuTarget(&target))) target->get_IsEditable(&editable);
  if (!editable) e->put_Handled(TRUE);
  return S_OK;
}

// The page stays the page: no new windows, no navigating away.
HRESULT OnNewWindow(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* e) {
  e->put_Handled(TRUE);
  return S_OK;
}

HRESULT OnNavigationStarting(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* e) {
  LPWSTR uri = nullptr;
  if (SUCCEEDED(e->get_Uri(&uri)) && uri) {
    if (wcsncmp(uri, L"http", 4) == 0 || wcsncmp(uri, L"file:", 5) == 0) e->put_Cancel(TRUE);
    CoTaskMemFree(uri);
  }
  return S_OK;
}

std::wstring LoadUi() {
  HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kUiResource), RT_RCDATA);
  HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
  const char* p = mem ? static_cast<const char*>(LockResource(mem)) : nullptr;
  if (!p) return {};
  int n = (int)SizeofResource(nullptr, res);
  if (n >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0) {
    p += 3;
    n -= 3;
  }
  return Wide(std::string_view(p, n));
}

void OnController(HRESULT hr, ICoreWebView2Controller* raw) {
  if (SUCCEEDED(hr) && raw) {
    g_ctl = raw;
    g_ctl->get_CoreWebView2(&g_view);
  }
  if (!g_view) {
    Fatal(g_words->noWebView);
    DestroyWindow(g_hwnd);
    return;
  }
  ComPtr<ICoreWebView2Controller2> c2;
  if (SUCCEEDED(g_ctl.As(&c2))) c2->put_DefaultBackgroundColor({255, GetRValue(kBg), GetGValue(kBg), GetBValue(kBg)});
  ComPtr<ICoreWebView2Controller4> c4;
  if (SUCCEEDED(g_ctl.As(&c4))) c4->put_AllowExternalDrop(FALSE);  // a dropped file would replace the page
  ComPtr<ICoreWebView2Settings> s;
  if (SUCCEEDED(g_view->get_Settings(&s))) {
    s->put_AreDevToolsEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_IsZoomControlEnabled(FALSE);
    ComPtr<ICoreWebView2Settings3> s3;  // no F5, Ctrl+F, Ctrl+P...; copy and paste still work
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
  }
  EventRegistrationToken token;
  ComPtr<ICoreWebView2_11> v11;
  if (SUCCEEDED(g_view.As(&v11)))
    v11->add_ContextMenuRequested(Callback<ICoreWebView2ContextMenuRequestedEventHandler>(OnContextMenu).Get(), &token);
  g_view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(OnPageMessage).Get(), &token);
  g_view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(OnNewWindow).Get(), &token);
  g_view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(OnNavigationStarting).Get(), &token);
  RECT rc;
  GetClientRect(g_hwnd, &rc);
  g_ctl->put_Bounds(rc);
  g_ctl->put_IsVisible(IsWindowVisible(g_hwnd));
  g_view->NavigateToString(LoadUi().c_str());
}

void StartView() {
  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
      nullptr, g_dir.empty() ? nullptr : g_dir.c_str(), nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (SUCCEEDED(hr) && env)
              hr = env->CreateCoreWebView2Controller(
                  g_hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                              [](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
                                OnController(hr, c);
                                return S_OK;
                              })
                              .Get());
            if (FAILED(hr)) {
              Fatal(g_words->needRuntime);
              DestroyWindow(g_hwnd);
            }
            return S_OK;
          })
          .Get());
  if (FAILED(hr)) {
    Fatal(g_words->needRuntime);
    DestroyWindow(g_hwnd);
  }
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  if (m == taskbarCreated && taskbarCreated) {  // Explorer restarted: the tray icon is gone
    TrayAdd();
    return 0;
  }
  switch (m) {
    case WM_APP_RUN: {
      const std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(l));
      (*f)();
      return 0;
    }
    case WM_APP_SHOW:
      if (!ruler::Window()) ShowMain();
      return 0;
    case WM_APP_TRAY:
      switch (LOWORD(l)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
          StartMeasure();
          break;
        case NIN_BALLOONUSERCLICK:
          ShowMain();
          break;
        case WM_CONTEXTMENU: TrayMenu((short)LOWORD(w), (short)HIWORD(w)); break;
      }
      return 0;
    case WM_APP_SNAP:
      if (g_test) WriteSnapshot();
      return 0;
    case WM_HOTKEY:  // pressed again while measuring: done
      if (w == kHotkeyId) {
        if (ruler::Window()) ruler::Close();
        else StartMeasure();
      }
      return 0;
    case WM_COMMAND:  // the tray menu's items (and tests posting them)
      if (HIWORD(w) == 0 && LOWORD(w) >= kMenuMeasure && LOWORD(w) <= kMenuQuit) OnMenu(LOWORD(w));
      return 0;
    case WM_TIMER:
      if (w == kCaptureTimer) {
        KillTimer(h, kCaptureTimer);
        Capture();
      }
      return 0;
    case WM_SIZE:
      if (g_ctl) {
        if (IsWindowVisible(h)) g_ctl->put_IsVisible(w != SIZE_MINIMIZED);
        RECT rc;
        GetClientRect(h, &rc);
        g_ctl->put_Bounds(rc);
      }
      return 0;
    case WM_MOVE:  // keeps the page's popups (a select's list) by the window
      if (g_ctl) g_ctl->NotifyParentWindowPositionChanged();
      return 0;
    case WM_SETFOCUS:
      if (g_ctl) g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
      return 0;
    case WM_GETMINMAXINFO: {
      const UINT dpi = GetDpiForWindow(h);
      RECT r{0, 0, Scale(kMinW, dpi), Scale(kMinH, dpi)};
      AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
      reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
      return 0;
    }
    case WM_DPICHANGED: {
      const RECT* r = reinterpret_cast<const RECT*>(l);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_CLOSE:  // to the tray, where Ctrl+Alt+M still works
      HideMain();
      return 0;
    case WM_ENDSESSION:
      if (w) SavePlacement();
      return 0;
    case WM_DESTROY:
      if (IsWindowVisible(h)) SavePlacement();
      ruler::Close();
      UnregisterHotKey(h, kHotkeyId);
      Shell_NotifyIconW(NIM_DELETE, &g_nid);
      if (g_ctl) g_ctl->Close();
      g_ctl.Reset();
      g_view.Reset();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  g_inst = inst;

  // --tray: started with Windows, only the tray icon. For tests: --data <folder> keeps everything
  // there, measures over a made-up screen without showing it, registers no shortcut and runs
  // alongside a normal copy.
  bool trayOnly = false;
  int argc = 0;
  if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
    for (int i = 1; i < argc; i++) {
      if (wcscmp(argv[i], L"--tray") == 0) trayOnly = true;
      if (wcscmp(argv[i], L"--data") == 0 && i + 1 < argc) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(argv[++i], MAX_PATH, full, nullptr)) g_dir = full;
        g_test = true;
      }
    }
    LocalFree(argv);
  }

  // One copy at a time: a second start shows the first one's window. A test copy runs alongside.
  if (!g_test) {
    CreateMutexW(nullptr, FALSE, kMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
      if (HWND other = FindWindowW(kClass, nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(other, &pid);
        AllowSetForegroundWindow(pid);
        PostMessageW(other, WM_APP_SHOW, 0, 0);
      }
      return 0;
    }
  }
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

  if (g_dir.empty()) g_dir = DataDir();
  if (!g_dir.empty()) g_cfg = core::LoadSettings(ReadAll(g_dir + L"\\settings.txt"));
  g_words = &WordsFor(g_cfg.lang);

  g_iconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
  g_iconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                  GetSystemMetrics(SM_CYSMICON), 0);
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = g_iconBig;
  wc.hIconSm = g_iconSmall;
  wc.hbrBackground = CreateSolidBrush(kBg);
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);

  // Centered in the primary monitor's work area, shrunk to fit it.
  const UINT dpi = GetDpiForSystem();
  RECT r{0, 0, Scale(kStartW, dpi), Scale(kStartH, dpi)};
  AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  RECT work{0, 0, r.right - r.left, r.bottom - r.top};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int w = std::min<int>(r.right - r.left, work.right - work.left);
  const int h = std::min<int>(r.bottom - r.top, work.bottom - work.top);
  g_hwnd = CreateWindowExW(0, kClass, g_words->appName, WS_OVERLAPPEDWINDOW, work.left + (work.right - work.left - w) / 2,
                           work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
  if (!g_hwnd) return 1;
  BOOL dark = TRUE;
  DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
  COLORREF caption = kBg;  // Windows 11: the title bar takes the page's color
  DwmSetWindowAttribute(g_hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof caption);

  // Where it was last closed (Windows pulls it onto a screen if that one is gone), still hidden.
  const std::string place = g_dir.empty() ? std::string() : ReadAll(g_dir + L"\\window.bin");
  WINDOWPLACEMENT wp{};
  if (place.size() == sizeof wp) std::memcpy(&wp, place.data(), sizeof wp);
  if (wp.length == sizeof wp) {
    g_showMax = wp.showCmd == SW_SHOWMAXIMIZED;
    wp.showCmd = SW_HIDE;
    wp.flags = 0;
    SetWindowPlacement(g_hwnd, &wp);
  }

  TrayAdd();
  g_hotkeyOk = g_test || RegisterHotKey(g_hwnd, kHotkeyId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'M');
  if (!g_test && Autostart()) SetAutostart(true);  // follows the exe if it was moved
  StartView();
  if (!trayOnly) ShowMain();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return (int)msg.wParam;
}
