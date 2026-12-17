// Tests of src/ruler.h, the measuring window. Run from the repo root:
// powershell -ExecutionPolicy Bypass -File build.ps1 -Test
// The user's screen is never touched: this exe makes a window station of its own (with its own
// desktop) and starts itself again inside it, where the window is driven with posted messages.
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <string>

#include "ruler.h"

static int g_fail = 0, g_pass = 0;
static FILE* g_log = stdout;

#define CHECK(...)                                                               \
  do {                                                                           \
    if (__VA_ARGS__) {                                                           \
      g_pass++;                                                                  \
    } else {                                                                     \
      g_fail++;                                                                  \
      std::fprintf(g_log, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
    }                                                                            \
  } while (0)

static void Pump(int ms) {
  const ULONGLONG end = GetTickCount64() + ms;
  MSG m;
  while (GetTickCount64() < end) {
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
    Sleep(5);
  }
}

// 400 x 400: white with a dark box from (100, 150) to (249, 279) (the mode bar is at the top).
static std::vector<uint32_t> Picture() {
  std::vector<uint32_t> px(400 * 400, 0xFFFFFF);
  for (int y = 150; y <= 279; y++)
    for (int x = 100; x <= 249; x++) px[y * 400 + x] = 0x202020;
  return px;
}

static ruler::Words TestWords() {
  ruler::Words w;
  w.modes[0] = L"Box", w.modes[1] = L"Cross", w.modes[2] = L"Horizontal", w.modes[3] = L"Vertical";
  w.help = L"Esc to close";
  w.at = "at";
  w.copied = L"Copied";
  return w;
}

static void Tests() {
  const HINSTANCE inst = GetModuleHandleW(nullptr);
  std::string copied;
  bool closed = false;
  int changes = 0;
  const auto start = [&](const char* mode, bool show) {
    ruler::Options o;
    o.mode = mode;
    o.show = show;
    copied.clear(), closed = false;
    return ruler::Show(inst, Picture(), 400, 400, 0, 0, o, TestWords(), [&](const std::string& t) { copied = t; }, [&] { closed = true; },
                       [&] { changes++; });
  };
  const auto post = [](UINT m, int x, int y, WPARAM w = 0) { PostMessageW(ruler::Window(), m, w, MAKELPARAM(x, y)); };

  // Box: drag, the size is the pixels covered (both ends in), copied on letting go.
  CHECK(start("bounds", false));
  CHECK(ruler::Window() && !IsWindowVisible(ruler::Window()));  // tests: never shown
  CHECK(!start("cross", false));                                  // one at a time
  post(WM_MOUSEMOVE, 20, 120);
  post(WM_LBUTTONDOWN, 20, 120, MK_LBUTTON);
  post(WM_MOUSEMOVE, 139, 169, MK_LBUTTON);
  Pump(100);
  ruler::Measure m = ruler::Current();
  CHECK(m.any && m.box.left == 20 && m.box.top == 120 && m.box.right == 139 && m.box.bottom == 169 && m.w == 120 && m.h == 50);
  CHECK(copied.empty());
  post(WM_LBUTTONUP, 139, 169);
  Pump(100);
  CHECK(copied == "120 \xC3\x97 50");
  CHECK(ruler::LabelNow().main == "120 \xC3\x97 50 px");
  // The frame is drawn just outside the box, in the line color.
  std::vector<uint32_t> shot = ruler::Snapshot();
  CHECK(shot.size() == 400u * 400);
  const uint32_t line = 0xFF40A0;  // kLine as 0x00RRGGBB
  CHECK(shot[119 * 400 + 60] == line && shot[170 * 400 + 60] == line && shot[140 * 400 + 19] == line && shot[140 * 400 + 140] == line);
  CHECK(shot[120 * 400 + 60] == 0xFFFFFF);  // the box's own first row: untouched
  CHECK(changes > 3);

  // Keys: 2 is Cross. On the dark box: its edges.
  post(WM_KEYDOWN, 0, 0, '2');
  post(WM_MOUSEMOVE, 150, 200);
  Pump(100);
  m = ruler::Current();
  CHECK(m.any && m.cross.left == 100 && m.cross.right == 249 && m.cross.top == 150 && m.cross.bottom == 279 && m.w == 150 && m.h == 130);
  CHECK(ruler::LabelNow().copy == "150 \xC3\x97 130");
  shot = ruler::Snapshot();
  CHECK(shot[200 * 400 + 100] == line && shot[200 * 400 + 249] == line && shot[150 * 400 + 150] == line && shot[279 * 400 + 150] == line);
  CHECK(shot[199 * 400 + 120] == 0x202020);  // beside the line: the picture
  post(WM_LBUTTONDOWN, 150, 200, MK_LBUTTON);  // a click copies
  Pump(100);
  CHECK(copied == "150 \xC3\x97 130");

  // 3 Horizontal, 4 Vertical: one side only. On white left of the box.
  post(WM_KEYDOWN, 0, 0, '3');
  post(WM_MOUSEMOVE, 50, 200);
  Pump(100);
  m = ruler::Current();
  CHECK(m.w == 100 && m.h == 0 && ruler::LabelNow().copy == "100");
  post(WM_KEYDOWN, 0, 0, '4');
  Pump(100);
  m = ruler::Current();
  CHECK(m.w == 0 && m.h == 400 && ruler::LabelNow().main == "400 px");
  // Space goes round the modes; L turns the loupe off and on; the wheel zooms.
  post(WM_KEYDOWN, 0, 0, VK_SPACE);
  Pump(50);
  CHECK(ruler::S().mode == 0);
  post(WM_KEYDOWN, 0, 0, 'L');
  Pump(50);
  CHECK(!ruler::S().opt.loupe);
  const int zoom = ruler::S().opt.zoom;
  PostMessageW(ruler::Window(), WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(50, 200));
  Pump(50);
  CHECK(ruler::S().opt.zoom == zoom + 1);
  // Esc closes.
  post(WM_KEYDOWN, 0, 0, VK_ESCAPE);
  Pump(100);
  CHECK(closed && ruler::Window() == nullptr);

  // Shown for real (on this test desktop): a right click closes it.
  CHECK(start("vertical", true));
  CHECK(ruler::Window() && ruler::S().opt.show);  // (a desktop no one sees may not report it visible)
  RECT rc{};
  GetWindowRect(ruler::Window(), &rc);
  CHECK(rc.right - rc.left == 400 && rc.bottom - rc.top == 400);
  post(WM_MOUSEMOVE, 175, 220);
  Pump(100);
  CHECK(ruler::Current().h == 130 && ruler::Current().w == 0);
  post(WM_RBUTTONUP, 175, 220);
  Pump(100);
  CHECK(closed && !ruler::Window());

  // Nothing to measure from an empty picture.
  ruler::Options o;
  CHECK(!ruler::Show(inst, {}, 0, 0, 0, 0, o, TestWords(), nullptr, nullptr));
}

static std::wstring ObjectName(HANDLE h) {
  wchar_t name[256] = {};
  DWORD need = 0;
  if (!h || !GetUserObjectInformationW(h, UOI_NAME, name, sizeof name, &need)) return {};
  return name;
}

static int Child(const wchar_t* logPath, const wchar_t* station) {
  if (_wfopen_s(&g_log, logPath, L"w") != 0 || !g_log) return 4;
  const std::wstring here = ObjectName(GetProcessWindowStation());
  if (here.empty() || here != station || _wcsicmp(here.c_str(), L"WinSta0") == 0) {
    std::fprintf(g_log, "FAIL not in a window station of its own: the user's screen is left alone\n");
    std::fclose(g_log);
    return 3;
  }
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  Tests();
  std::fprintf(g_log, "ruler: %d passed, %d failed\n", g_pass, g_fail);
  std::fclose(g_log);
  return g_fail ? 1 : 0;
}

int wmain(int argc, wchar_t** argv) {
  if (argc == 4 && wcscmp(argv[1], L"--child") == 0) return Child(argv[2], argv[3]);
  HWINSTA mine = GetProcessWindowStation();
  HWINSTA ws = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
  const std::wstring name = ws ? ObjectName(ws) : std::wstring();
  HDESK desk = nullptr;
  if (ws && !name.empty() && SetProcessWindowStation(ws)) {
    desk = CreateDesktopW(L"Default", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    SetProcessWindowStation(mine);
  }
  if (!desk) {
    std::printf("FAIL can't make a window station and desktop (error %lu)\n", GetLastError());
    return 1;
  }
  wchar_t exe[MAX_PATH], tmp[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring log = std::wstring(tmp) + L"screen-ruler-test-" + std::to_wstring(GetCurrentProcessId()) + L".log";
  std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --child \"" + log + L"\" " + name;
  std::wstring where = name + L"\\Default";
  STARTUPINFOW si{sizeof si};
  si.lpDesktop = where.data();
  PROCESS_INFORMATION pi{};
  int code = 1;
  if (CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) {
      DWORD exit = 1;
      GetExitCodeProcess(pi.hProcess, &exit);
      code = (int)exit;
    } else {
      TerminateProcess(pi.hProcess, 1);
      std::printf("FAIL the tests took too long\n");
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  } else {
    std::printf("FAIL can't start the tests in the window station (error %lu)\n", GetLastError());
  }
  FILE* f = nullptr;
  if (_wfopen_s(&f, log.c_str(), L"r") == 0 && f) {
    char line[512];
    while (std::fgets(line, sizeof line, f)) std::fputs(line, stdout);
    std::fclose(f);
  } else {
    std::printf("FAIL no log from the tests\n");
    code = 1;
  }
  DeleteFileW(log.c_str());
  CloseDesktop(desk);
  CloseWindowStation(ws);
  return code;
}
