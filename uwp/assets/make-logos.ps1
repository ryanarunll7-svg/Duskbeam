# Draws the Duskbeam logo and writes every image the package uses. Run it again after changing the design.
# The same mark is drawn in the menu by mark() in src/ui.cpp.
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$night = [Drawing.ColorTranslator]::FromHtml("#1B1B3A")

function New-RoundPath([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
  $p = New-Object Drawing.Drawing2D.GraphicsPath
  $d = 2 * $r
  $p.AddArc($x, $y, $d, $d, 180, 90); $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
  $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90); $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
  $p.CloseFigure(); $p
}

# The mark is designed on a 132-unit square: half a sun above a beam that widens towards you.
function Add-Mark($g, [float]$x, [float]$y, [float]$size) {
  $state = $g.Save()
  $g.TranslateTransform($x, $y); $g.ScaleTransform($size / 132, $size / 132)
  $g.FillPie((New-Object Drawing.SolidBrush ([Drawing.ColorTranslator]::FromHtml("#FFB347"))), 38, 34, 56, 56, 180, 180)
  foreach ($bar in @(38, 70, 56, "#FF8A5B"), @(30, 83, 72, "#E8618C"), @(22, 96, 88, "#8E5BD6")) {
    $g.FillPath((New-Object Drawing.SolidBrush ([Drawing.ColorTranslator]::FromHtml($bar[3]))), (New-RoundPath $bar[0] $bar[1] $bar[2] 7 3.49))
  }
  $g.Restore($state)
}

function Save-Logo([string]$name, [int]$w, [int]$h, [scriptblock]$draw) {
  foreach ($scale in 1, 2, 4) {
    $over = 4 # draw larger, then shrink, for clean edges at small sizes
    $big = New-Object Drawing.Bitmap ($w * $scale * $over), ($h * $scale * $over)
    $g = [Drawing.Graphics]::FromImage($big)
    $g.SmoothingMode = "AntiAlias"; $g.TextRenderingHint = "AntiAlias"; $g.Clear($night)
    $g.ScaleTransform($scale * $over, $scale * $over)
    & $draw $g
    $g.Dispose()
    $out = New-Object Drawing.Bitmap ($w * $scale), ($h * $scale)
    $g = [Drawing.Graphics]::FromImage($out)
    $g.InterpolationMode = "HighQualityBicubic"; $g.PixelOffsetMode = "HighQuality"
    $edges = New-Object Drawing.Imaging.ImageAttributes; $edges.SetWrapMode("TileFlipXY")
    $g.DrawImage($big, (New-Object Drawing.Rectangle 0, 0, $out.Width, $out.Height), 0, 0, $big.Width, $big.Height, "Pixel", $edges)
    $g.Dispose(); $big.Dispose()
    $suffix = if ($scale -eq 1) { "" } else { ".scale-$($scale)00" }
    $out.Save((Join-Path $PSScriptRoot "$name$suffix.png"), [Drawing.Imaging.ImageFormat]::Png)
    $out.Dispose()
  }
}

function Add-Name($g, [float]$x, [float]$y, [float]$size) {
  $font = New-Object Drawing.Font "Segoe UI Semibold", $size, ([Drawing.FontStyle]::Regular), ([Drawing.GraphicsUnit]::Pixel)
  $format = New-Object Drawing.StringFormat ([Drawing.StringFormat]::GenericTypographic)
  $format.Alignment = "Center"; $format.LineAlignment = "Center"
  $g.DrawString("Duskbeam", $font, [Drawing.Brushes]::White, $x, $y, $format)
}

Save-Logo "Square44x44Logo" 44 44 { param($g) Add-Mark $g -2 -3 48 }
Save-Logo "StoreLogo" 50 50 { param($g) Add-Mark $g -2 -3 54 }
Save-Logo "Square150x150Logo" 150 150 { param($g) Add-Mark $g 5 2 140 }
Save-Logo "Wide310x150Logo" 310 150 { param($g) Add-Mark $g 10 20 106; Add-Name $g 208 74 38 }
Save-Logo "SplashScreen" 620 300 { param($g) Add-Mark $g 225 22 170; Add-Name $g 310 222 48 }
