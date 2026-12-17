# Draws res\app.ico: a dark rounded square with a pink ruler (ticks along it) at an angle, as PNG images
# from 16 to 256 px.
# Rerun after changing the design, then rebuild.
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
# ASCII-only on purpose: PowerShell 5.1 reads a BOM-less .ps1 as the ANSI codepage.
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$pngs = New-Object 'System.Collections.Generic.List[byte[]]'

function P([single]$x, [single]$y) { New-Object System.Drawing.PointF ($x * $script:w), ($y * $script:w) }

foreach ($s in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

    # Rounded square filling the image, corner radius ~23%.
    $script:w = [single]$s
    $w = $script:w
    $r = $w * 0.23
    $d = 2 * $r
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddArc(0, 0, $d, $d, 180, 90)
    $path.AddArc($w - $d, 0, $d, $d, 270, 90)
    $path.AddArc($w - $d, $w - $d, $d, $d, 0, 90)
    $path.AddArc(0, $w - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    $rect = New-Object System.Drawing.RectangleF 0, 0, $w, $w
    $top = [System.Drawing.ColorTranslator]::FromHtml('#3b404c')
    $bottom = [System.Drawing.ColorTranslator]::FromHtml('#1b1e25')
    $fill = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, $top, $bottom, ([single]60)
    $g.FillPath($fill, $path)

    # A pink ruler across, with ticks (long every third), turned 35 degrees.
    $state = $g.Save()
    $g.TranslateTransform([single]($w / 2), [single]($w / 2))
    $g.RotateTransform(-35)
    $len = $w * 0.86; $th = $w * 0.3
    $body = New-Object System.Drawing.Drawing2D.GraphicsPath
    $r = $w * 0.05; $x = -$len / 2; $y = -$th / 2; $d2 = 2 * $r
    $body.AddArc($x, $y, $d2, $d2, 180, 90); $body.AddArc($x + $len - $d2, $y, $d2, $d2, 270, 90)
    $body.AddArc($x + $len - $d2, $y + $th - $d2, $d2, $d2, 0, 90); $body.AddArc($x, $y + $th - $d2, $d2, $d2, 90, 90)
    $body.CloseFigure()
    $g.FillPath((New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml('#ff40a0'))), $body)
    $tick = New-Object System.Drawing.Pen ([System.Drawing.ColorTranslator]::FromHtml('#3a0f24')), ([single][math]::Max(1, $w * 0.03))
    $n = if ($s -lt 32) { 4 } else { 9 }
    for ($i = 1; $i -le $n; $i++) {
        $tx = $x + $len * $i / ($n + 1)
        $tl = if ($i % 3 -eq 0 -or $s -lt 32) { $th * 0.55 } else { $th * 0.32 }
        $g.DrawLine($tick, [single]$tx, [single]$y, [single]$tx, [single]($y + $tl))
    }
    $g.Restore($state)
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $pngs.Add($ms.ToArray())
}

# ICO: header, one 16-byte entry per image, then the PNG data.
$out = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter $out
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $px = [byte]($sizes[$i] % 256)   # 256 is written as 0
    $bw.Write($px); $bw.Write($px); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$pngs[$i].Length); $bw.Write([uint32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $bw.Write($p) }
$bw.Flush()
New-Item -ItemType Directory -Force -Path (Join-Path $root "res") | Out-Null
$ico = Join-Path $root "res\app.ico"
[System.IO.File]::WriteAllBytes($ico, $out.ToArray())
Write-Host "Wrote $ico ($([math]::Round($out.Length / 1KB)) KB)"
