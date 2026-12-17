# screen-ruler — plan

Screen Ruler (螢幕尺規) measures on-screen distances in physical pixels over a frozen picture of
the screen, with a loupe. It lives in the notification area; Ctrl+Alt+M starts measuring.

## v0.1 (2026-12-17)

### Starting
- Ctrl+Alt+M (`RegisterHotKey`; pressed again while measuring, it stops), a click on the tray
  icon, the tray menu's Measure, or the window's Measure button. If the shortcut is taken, the
  window says so.
- The settings window hides first if it's open (200 ms, then the screen is copied) and comes back
  after.
- Every monitor is copied (`BitBlt` with `CAPTUREBLT` of the virtual screen, physical pixels) and
  shown in a topmost window over all of them, with a cross cursor.

### Measuring
- Box: drag a rectangle; both corner pixels count (from 20 to 139 is 120). The frame is drawn just
  outside it. Letting go copies it.
- Cross: from the pointer, left, right, up and down while the color stays within the tolerance of
  the pointer's pixel (every channel); the label gives the width × height of that span, the lines
  are drawn with ticks at the ends.
- Horizontal / Vertical: only that line.
- The label by the pointer: "120 × 50 px" (or "79 px"); on a monitor scaled other than 100%, a
  second line "80 × 33 at 150%" (rounded). With nothing measured yet, the pointer's position.
- A click (Box: letting go; also Ctrl+C) copies "120 × 50" or "79"; the label's second line says
  Copied until the pointer moves.
- Keys: 1–4 the mode (Box, Cross, Horizontal, Vertical), Space or Tab the next one, L the loupe,
  the wheel zooms the loupe (5–31 pixels across), Esc or a right click stops. Switching to another
  window stops it too.
- The loupe and label go below right of the pointer, flipped and kept inside the pointer's
  monitor. A bar at the top of that monitor shows the modes (the current one in pink) and the keys.
- The mode, zoom and loupe in use when measuring are kept for next time.

### Window
- Measure button with the shortcut; the mode to start in (described); Edge tolerance 0–64 (default
  10); Show the loupe; Start with Windows; the keys while measuring. Opens centered at 600×680 CSS
  px the first time, then where it was last closed; minimum 460×480. Closing it (or Esc) hides it
  in the tray; the first time a balloon says so.
- Tray: tooltip "Screen Ruler: Ctrl+Alt+M to measure"; click: measure; right-click: Measure, Open
  Screen Ruler, Quit.

### Start with Windows
- `HKCU\...\Run`, value `ScreenRuler`: `"<exe>" --tray`, rewritten at start if on.

### Language
- Same as Windows (the first of the preferred languages: Traditional Chinese for
  zh-Hant/TW/HK/MO, else English), English or 繁體中文; the measuring bar, labels and tray follow.

### Files
- `%LOCALAPPDATA%\ScreenRuler`: `settings.txt` (`lang`, `mode` bounds/cross/horizontal/vertical,
  `tolerance` 0–64, `zoom` 0–6, `loupe` 1/0, `trayTip`), `window.bin`, WebView2's cache. The
  screen's picture is only in memory while measuring.
- `--tray`: only the tray icon. `--data <folder>` (tests): everything there, runs alongside a
  normal copy, no shortcut registered, `run.txt` instead of the Run key; measuring uses a made-up
  640×400 screen (`core::FakeScreen`) in a window that is never shown, `measure.txt` (open, mode,
  pointer, width, height, label, zoom, loupe) is written on every change, copies go to
  `copied.txt`, and `WM_APP+9` to the main window writes the measuring window's picture to
  `ruler.bmp`. `WM_COMMAND` 1 Measure, 2 Open, 3 Quit.

### Page ↔ app messages
- Page to app (strings): `ready`, `lang:<auto|en|zh-TW>`, `set:<key>=<value>` (settings.txt keys
  but `lang` and `trayTip`), `measure`, `autostart:<0|1>`, `hide`, `quit`.
- App to page (JSON, field `t`): `boot` (`ui`, `version`, `settings`, `hotkey`, `autostart`,
  `test`), `settings` (after measuring changed them), `autostart` (`on`), `toast` (`key`:
  measureFail, autostartFail).
