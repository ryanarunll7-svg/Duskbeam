# Packs the built exe and everything it needs into one signed .msix for Xbox Developer Mode.
param(
  [Parameter(Mandatory)][string]$BuildDir,
  [Parameter(Mandatory)][string]$OutDir,
  [string]$Version = "1.10.0.0"
)
$ErrorActionPreference = "Stop"

$kit = "${env:ProgramFiles(x86)}\Windows Kits\10"
$bin = Get-ChildItem "$kit\bin\10.*" -Directory | Sort-Object { [version]$_.Name } -Descending |
  Where-Object { Test-Path "$($_.FullName)\x64\makeappx.exe" } | Select-Object -First 1
if (-not $bin) { throw "makeappx.exe not found in the Windows SDK" }

$layout = Join-Path $BuildDir "layout"
Remove-Item $layout -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$layout\Assets", $OutDir | Out-Null
Copy-Item "$BuildDir\Release\ChiakiXbox.exe" $layout
Copy-Item "$BuildDir\vcpkg_installed\x64-uwp\bin\*.dll" $layout
Copy-Item "$PSScriptRoot\assets\*.png" "$layout\Assets"

# The app carries the Microsoft C++ runtime itself, so there is no second file to install.
$vclibs = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs\14.0\Appx\Retail\x64\Microsoft.VCLibs.x64.14.00.appx"
if (-not (Test-Path $vclibs)) { throw "Microsoft C++ runtime not found: $vclibs" }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$runtime = [IO.Compression.ZipFile]::OpenRead($vclibs)
try {
  foreach ($name in "msvcp140_app.dll", "vcruntime140_app.dll", "vcruntime140_1_app.dll") {
    $entry = $runtime.GetEntry($name)
    if (-not $entry) { throw "$name is missing from $vclibs" }
    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, "$layout\$name", $true)
  }
} finally { $runtime.Dispose() }

(Get-Content "$PSScriptRoot\Package.appxmanifest" -Raw).Replace("@VERSION@", $Version) |
  Set-Content "$layout\AppxManifest.xml" -Encoding utf8

# The resource index lets the console pick the sharper .scale-200 and .scale-400 images.
$priConfig = Join-Path $BuildDir "priconfig.xml"
& "$($bin.FullName)\x64\makepri.exe" createconfig /cf $priConfig /dq en-US /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makepri createconfig failed" }
$pri = [xml](Get-Content $priConfig -Raw)
$split = $pri.SelectSingleNode("/resources/packaging")
if ($split) { $null = $pri.resources.RemoveChild($split) } # keep every size in this one package
$pri.Save($priConfig)
& "$($bin.FullName)\x64\makepri.exe" new /pr $layout /cf $priConfig /mn "$layout\AppxManifest.xml" /of "$layout\resources.pri" /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makepri failed" }

$msix = Join-Path $OutDir "Duskbeam_${Version}_x64.msix"
& "$($bin.FullName)\x64\makeappx.exe" pack /o /d $layout /p $msix
if ($LASTEXITCODE -ne 0) { throw "makeappx failed" }

# Self-signed test certificate, generated per build. The subject must match the manifest Publisher.
$cert = New-SelfSignedCertificate -Type Custom -Subject "CN=ChiakiXbox" -KeyUsage DigitalSignature `
  -CertStoreLocation "Cert:\CurrentUser\My" `
  -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
& "$($bin.FullName)\x64\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint $msix
if ($LASTEXITCODE -ne 0) { throw "signtool failed" }
