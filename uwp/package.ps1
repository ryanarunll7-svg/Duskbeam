# Packs the built exe and DLLs into a signed .msix for Xbox Developer Mode sideloading.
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
(Get-Content "$PSScriptRoot\Package.appxmanifest" -Raw).Replace("@VERSION@", $Version) |
  Set-Content "$layout\AppxManifest.xml" -Encoding utf8

$msix = Join-Path $OutDir "ChiakiXbox_${Version}_x64.msix"
& "$($bin.FullName)\x64\makeappx.exe" pack /o /d $layout /p $msix
if ($LASTEXITCODE -ne 0) { throw "makeappx failed" }

# Self-signed test certificate, generated per build. The subject must match the manifest Publisher.
$cert = New-SelfSignedCertificate -Type Custom -Subject "CN=ChiakiXbox" -KeyUsage DigitalSignature `
  -CertStoreLocation "Cert:\CurrentUser\My" `
  -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
& "$($bin.FullName)\x64\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint $msix
if ($LASTEXITCODE -ne 0) { throw "signtool failed" }
Export-Certificate -Cert $cert -FilePath (Join-Path $OutDir "ChiakiXbox.cer") | Out-Null

$vclibs = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs\14.0\Appx\Retail\x64\Microsoft.VCLibs.x64.14.00.appx"
if (-not (Test-Path $vclibs)) { throw "VCLibs dependency package not found: $vclibs" }
Copy-Item $vclibs $OutDir
