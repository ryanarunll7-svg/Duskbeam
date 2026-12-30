# Builds the Xbox package on a 64-bit Windows 10/11 PC. Started by BUILD-ON-WINDOWS.cmd.
# Everything except the Visual Studio Build Tools lives in C:\ChiakiBuild. Safe to run again.
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
Add-Type -AssemblyName System.IO.Compression.FileSystem
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$work = "C:\ChiakiBuild"
$repo = "https://github.com/ryanarunll7-svg/Chiaki-Xbox.git"
$out  = Join-Path ([Environment]::GetFolderPath("Desktop")) "ChiakiXbox"
$log  = Join-Path $out "build-log.txt"
New-Item -ItemType Directory -Force $work, $out | Out-Null
Set-Content $log "Chiaki Xbox build $(Get-Date -Format s)"

function Say($text) {
  Write-Host "`n=== $text" -ForegroundColor Cyan
  Add-Content $log "`n=== $text"
}

# Runs a program, shows and logs its output, and stops on failure.
function Run($exe, [string[]]$arguments) {
  $ErrorActionPreference = "Continue"   # Windows PowerShell treats stderr text as an error otherwise
  & $exe $arguments 2>&1 | ForEach-Object { $line = "$_"; Write-Host $line; Add-Content $log $line }
  if ($LASTEXITCODE -ne 0) { throw "$(Split-Path $exe -Leaf) failed with code $LASTEXITCODE" }
}

function Get-Zip($url, $sha256, $folder) {
  if (Test-Path "$folder\.ready") { return }
  $zip = "$folder.zip"
  Invoke-WebRequest $url -OutFile $zip -UseBasicParsing
  if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $sha256) { throw "Download is damaged or was changed: $url" }
  if (Test-Path $folder) { Remove-Item $folder -Recurse -Force }
  [IO.Compression.ZipFile]::ExtractToDirectory($zip, $folder)
  Remove-Item $zip
  New-Item -ItemType File "$folder\.ready" | Out-Null
}

try {
  Say "Checking this PC"
  $os = Get-CimInstance Win32_OperatingSystem
  $ram = [math]::Round($os.TotalVisibleMemorySize / 1MB)
  $free = [math]::Round((Get-PSDrive C).Free / 1GB)
  $cores = [Environment]::ProcessorCount
  $info = "$($os.Caption) build $($os.BuildNumber), $ram GB memory, $cores processor threads, $free GB free on C:"
  Write-Host $info; Add-Content $log $info
  if (-not [Environment]::Is64BitOperatingSystem) { throw "This needs 64-bit Windows." }
  if ([int]$os.BuildNumber -lt 18363) { throw "Windows 10 version 1909 or newer is needed. Run Windows Update first." }

  # Keep the PC awake while this window is open.
  Add-Type -Namespace Chiaki -Name Power -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags);'
  [Chiaki.Power]::SetThreadExecutionState([uint32]2147483649) | Out-Null

  $components = @(
    "Microsoft.VisualStudio.Workload.VCTools",
    "Microsoft.VisualStudio.Workload.UniversalBuildTools",
    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
    "Microsoft.VisualStudio.Component.VC.CMake.Project",
    "Microsoft.VisualStudio.Component.Windows11SDK.26100",
    "Microsoft.VisualStudio.ComponentGroup.UWP.VC.BuildTools",
    "Microsoft.VisualStudio.ComponentGroup.NativeDesktop.Llvm.Clang")
  $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
  function Find-VS {
    if (Test-Path $vswhere) {
      & $vswhere -products * -version "[17.0,18.0)" -latest -requires $components -property installationPath
    }
  }
  $vs = Find-VS
  if (-not $vs) {
    if ($free -lt 40) { throw "Free up space first: about 40 GB is needed on C:, and $free GB is free." }
    Say "Installing Microsoft's free build tools (large download; click Yes if Windows asks)"
    $setup = "$work\vs_BuildTools.exe"
    Invoke-WebRequest "https://aka.ms/vs/17/release/vs_buildtools.exe" -OutFile $setup -UseBasicParsing
    $signature = Get-AuthenticodeSignature $setup
    if ($signature.Status -ne "Valid" -or $signature.SignerCertificate.Subject -notmatch "O=Microsoft Corporation") {
      throw "The Microsoft installer did not pass its signature check."
    }
    $options = @("--passive", "--wait", "--norestart")
    foreach ($c in $components) { $options += @("--add", $c) }
    $process = Start-Process $setup -ArgumentList $options -Verb RunAs -Wait -PassThru
    $vs = Find-VS
    if (-not $vs) { throw "The build tools did not finish installing (code $($process.ExitCode)). Restart the PC and run this again." }
  }
  $cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

  Say "Getting Git and Python (kept inside $work)"
  Get-Zip "https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/MinGit-2.56.1.2-64-bit.zip" `
    "e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28" "$work\git"
  Get-Zip "https://www.nuget.org/api/v2/package/python/3.12.8" `
    "406856be971d957e0bee7a5cefe20a5ec78d70a495e9e33cd0e53d31faec049d" "$work\python"
  $git = "$work\git\cmd\git.exe"
  $python = "$work\python\tools\python.exe"
  $env:PATH = "$work\git\cmd;$env:PATH"
  Run $python @("-m", "pip", "install", "--disable-pip-version-check", "protobuf", "grpcio-tools", "setuptools")

  Say "Getting the newest app code"
  $src = "$work\src"
  if (-not (Test-Path "$src\.git")) { Run $git @("clone", $repo, $src) }
  Run $git @("-C", $src, "fetch", "origin", "main")
  Run $git @("-C", $src, "reset", "--hard", "origin/main")
  Run $git @("-C", $src, "log", "-1", "--format=App version: %h %s")

  Say "Getting the library builder"
  $vcpkg = "$work\vcpkg"
  $baseline = (Get-Content "$src\uwp\vcpkg.json" -Raw | ConvertFrom-Json).'builtin-baseline'
  if (-not (Test-Path "$vcpkg\.cloned")) {
    if (Test-Path $vcpkg) { Remove-Item $vcpkg -Recurse -Force }   # an interrupted download
    Run $git @("clone", "https://github.com/microsoft/vcpkg", $vcpkg)
    New-Item -ItemType File "$vcpkg\.cloned" | Out-Null
  }
  Run $git @("-C", $vcpkg, "checkout", "--quiet", $baseline)
  Run "$vcpkg\bootstrap-vcpkg.bat" @("-disableMetrics")

  # Finished libraries are kept here, so a second run does not rebuild them.
  $env:VCPKG_DEFAULT_BINARY_CACHE = "$work\cache"
  New-Item -ItemType Directory -Force $env:VCPKG_DEFAULT_BINARY_CACHE | Out-Null
  # About 2 GB of memory per compile job keeps a small PC from grinding to a halt.
  $jobs = [math]::Max(1, [math]::Min($cores, [math]::Floor($ram / 2)))
  $env:VCPKG_MAX_CONCURRENCY = "$jobs"

  Say "Building the video, audio and security libraries (the slow part, first time only)"
  # Load the UWP compiler environment. Visual Studio's own project type has no Clang for UWP, so Ninja is used.
  cmd /c "`"$vs\VC\Auxiliary\Build\vcvarsall.bat`" x64 uwp >nul 2>nul & set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
  }
  $clang = "$vs\VC\Tools\Llvm\x64\bin\clang-cl.exe"
  $ninja = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
  $build = "$work\build"
  if (Test-Path $build) { Remove-Item $build -Recurse -Force }
  Run $cmake @("-S", "$src\uwp", "-B", $build, "-G", "Ninja Multi-Config",
    "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_C_COMPILER=$clang", "-DCMAKE_CXX_COMPILER=$clang",
    "-DCMAKE_SYSTEM_NAME=WindowsStore", "-DCMAKE_SYSTEM_VERSION=10.0.26100.0",
    "-DCMAKE_TOOLCHAIN_FILE=$vcpkg\scripts\buildsystems\vcpkg.cmake",
    "-DVCPKG_TARGET_TRIPLET=x64-uwp", "-DPython3_EXECUTABLE=$python")

  Say "Building the Xbox app"
  Run $cmake @("--build", $build, "--config", "Release", "--parallel", "$jobs")

  Say "Making the Xbox package"
  $now = Get-Date
  $version = "1.10.$([int]($now - [datetime]'2026-01-01').TotalDays).$($now.Hour * 60 + $now.Minute)"
  Remove-Item "$out\*.msix" -ErrorAction SilentlyContinue
  Run "powershell.exe" @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "$src\uwp\package.ps1",
    "-BuildDir", $build, "-OutDir", $out, "-Version", $version)

  Say "SUCCESS. The Xbox package is in the ChiakiXbox folder on the desktop."
}
catch {
  Say "STOPPED: $($_.Exception.Message)"
  # Add the ends of the newest library logs, where the real error usually is.
  Get-ChildItem "$work\vcpkg\buildtrees\*\*.log" -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 4 | ForEach-Object {
      Add-Content $log "`n--- $($_.FullName)"
      Get-Content $_.FullName -Tail 80 | Add-Content $log
    }
  Write-Host "`nSend the file build-log.txt from the ChiakiXbox folder on the desktop to Claude." -ForegroundColor Yellow
}
Invoke-Item $out
