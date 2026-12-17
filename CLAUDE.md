# 螢幕尺規（screen-ruler）

量螢幕上的像素距離：方框、十字、水平、垂直四種模式，游標旁有放大鏡，按一下複製。Ctrl+Alt+M 或系統匣圖示開始，量的時候畫面是凍結的截圖。功能與規則見 [docs/PLAN.md](docs/PLAN.md)。共用規則在上層的 `CLAUDE.md`，並行開發規則在 `../.automation/README.md`；這裡只寫本專案的結構和例外。

## 結構
- `src/main.cpp`：主視窗、WebView2、系統匣、快捷鍵（`RegisterHotKey` Ctrl+Alt+M）、擷取螢幕後開量測視窗、剪貼簿、開機啟動；頁面訊息一律 `Defer` 後在 `OnPage` 處理
- `src/ruler.h`：量測視窗（`Weili920.ScreenRuler.Overlay`）：狀態、繪圖（雙緩衝、`WM_PRINTCLIENT`）、滑鼠鍵盤、`Current()`／`LabelNow()`／`Snapshot()` 給測試用
- `src/core.h`：settings.txt、`Reach`／`CrossAt`（邊緣掃描）、`Span`、量測文字（含縮放後尺寸）、放大鏡（從 color-picker 搬來）、`FakeScreen`，`tests/core_test.cpp` 測
- `tests/ruler_test.cpp`：量測視窗，在自建的 window station／desktop 裡用 `PostMessage` 驅動（不碰使用者的螢幕）
- `src/ui.html`：設定頁；`MODES` 要和 ruler.h `kModes` 一致（測試會比對）
- 資料在 `%LOCALAPPDATA%\ScreenRuler`：`settings.txt`、`window.bin`、`EBWebView\`

## 建置與驗證
- 建置 → `out\screen-ruler.exe`（約 274 KB）；視窗類別 `Weili920.ScreenRuler`
- 測試：`node tests/core.test.js`、`build.ps1 -Test`（core_test、ruler_test）
- 實際 exe 測試：`--data <暫存資料夾> --tray`。量測用 640×400 的假螢幕、視窗不顯示；對 `Weili920.ScreenRuler.Overlay` `PostMessage` 滑鼠和按鍵，讀 `measure.txt`、`copied.txt`；對主視窗送 `WM_APP+9` 拿 `ruler.bmp`
  - 量測視窗的模式列在螢幕上方：測試的量測點要避開那一帶
  - 在沒人看的測試 desktop 上 `IsWindowVisible` 可能回報 false，別拿來斷言
- 自動測不到：真的擷取螢幕、真的快捷鍵、在使用者桌面上拖曳、多螢幕不同 DPI

## 例外與注意
- `windows.h` 會把 `small` 定義成巨集（rpcndr.h），變數別叫 `small`
- 量測視窗被切走（`WM_ACTIVATE` 變 inactive）就關閉，但只在它曾經被啟用過之後

## 慣例
- 介面語言：英文和繁體中文（預設跟隨 Windows 慣用語言清單第一個，可切換）。頁面的字放 `WORDS`（兩種語言鍵要一致），HTML 用 `data-t`；main.cpp 自己說的字（系統匣、量測視窗的模式名、提示、「已複製」）放 `Words`（`kEnglish`／`kChinese`）
