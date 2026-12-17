# AGENTS.md

Project notes for coding agents. The full notes (in Traditional Chinese) are in [CLAUDE.md](CLAUDE.md);
the shared rules for every project here are in the parent folder's `CLAUDE.md`, and the rules for
parallel Codex/Claude work in `../.automation/README.md`.

- A C++ Win32 + WebView2 tray app: `build.ps1` -> `out\screen-ruler.exe`; `build.ps1 -Test` runs
  `tests/core_test.cpp` (settings, edges, labels, loupe) and `tests/ruler_test.cpp` (the measuring
  window, in a window station of its own: never the user's screen).
- `ruler.h` is the measuring window over a frozen copy of the screen; `core.h` the math.
- Every word is in `WORDS.en` and `WORDS['zh-TW']` (page) and `kEnglish` / `kChinese` (main.cpp).
- UI language: English and Traditional Chinese, following Windows, switchable.
- Real-exe tests: `--data <folder> --tray` measures over a made-up screen in a hidden window; post
  mouse and key messages to `Weili920.ScreenRuler.Overlay`, read `measure.txt`, `copied.txt`, and
  `ruler.bmp` (post `WM_APP+9` to the main window).
