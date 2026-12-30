@echo off
rem Double-click on a 64-bit Windows 10/11 PC. Always fetches the newest build script first.
title Chiaki Xbox build
set "W=C:\ChiakiBuild"
if not exist "%W%" mkdir "%W%"
curl.exe -fsSL -o "%W%\build-windows.ps1" https://raw.githubusercontent.com/ryanarunll7-svg/Chiaki-Xbox/main/uwp/build-windows.ps1
if errorlevel 1 (
  echo Could not download the build script. Check the internet connection and try again.
  pause
  exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%W%\build-windows.ps1"
pause
