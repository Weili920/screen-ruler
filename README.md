# screen-ruler

A small Windows app that measures things on screen in pixels: drag a box, or point at something
and see how far its color reaches. A loupe by the pointer shows each pixel. The interface is in
English or Traditional Chinese (螢幕尺規), following Windows.

- **One exe, nothing installed.** About 275 KB, using the WebView2 that ships with Windows 11.
- **Four ways to measure.** Box (drag a rectangle: width × height), Cross (the edges around the
  pointer, across and down), Horizontal and Vertical (one of those). Switch with 1–4 or Space.
- **Real pixels.** Sizes are the screen's physical pixels, both ends counted; on a scaled screen
  the label also gives them at 100% ("80 × 53 at 150%").
- **A loupe** by the pointer, zoomed with the wheel (5 to 31 pixels across), with the center
  pixel framed.
- **Copy with a click** (a box copies when you let go): `100 × 40`, ready to paste.
- **Out of the way.** Ctrl+Alt+M from anywhere, or the icon in the notification area. The screen
  is frozen while measuring, so menus and tooltips stay put; Esc or a right click ends it.

## Use

1. Download `screen-ruler.exe` from [Releases](../../releases) and run it.
2. Press **Ctrl+Alt+M** (or click **Measure**, or the tray icon). The screen freezes with a bar
   at the top showing the modes.
3. Drag a box, or switch to Cross / Horizontal / Vertical and point. Click to copy, Esc to stop.

Edge tolerance (in the window) sets how different a color must be to count as an edge: 0 stops
at any change; higher looks past gradients and anti-aliasing.

Windows SmartScreen may warn about an unknown publisher the first time, because the exe isn't
signed. Click "More info", then "Run anyway".

Settings are in `%LOCALAPPDATA%\ScreenRuler`. To uninstall, turn off "Start with Windows", quit
it, then delete the exe and that folder.

**Requirements:** Windows 10 or 11 (x64) with the
[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).
Windows 11 already has it.

## How it works

Measuring copies every monitor (`BitBlt` of the virtual screen, in physical pixels: the app is
per-monitor DPI aware) and shows it in a window over all of them. Cross, Horizontal and Vertical
walk from the pointer until a pixel's color differs by more than the tolerance on any channel.
The scale for the "at 100%" figure is the DPI of the monitor under the pointer.

See [docs/PLAN.md](docs/PLAN.md) for the details.

## Build

You need Visual Studio 2022 or later, or just the Build Tools, with the
**Desktop development with C++** workload. Then run:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1        # out\screen-ruler.exe
powershell -ExecutionPolicy Bypass -File build.ps1 -Test  # tests of src\core.h and src\ruler.h
node tests/core.test.js                                   # tests of the settings page
```

The script downloads the WebView2 SDK from nuget.org into `third_party\` the first time. The
measuring window's tests run in a window station of their own, never on your screen. The icon is
drawn by `tools\make-icon.ps1`.
