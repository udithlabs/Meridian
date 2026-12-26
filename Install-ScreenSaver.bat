@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Meridian screen saver - install
cd /d "%~dp0"

if not exist "Meridian.exe" (
  echo Meridian.exe was not found next to this file.
  echo Unzip the whole Meridian folder first, then run this again from inside it.
  echo.
  pause
  exit /b 1
)

rem Registry reads/writes run natively inside Meridian.exe via Win32 APIs (never expanded by cmd.exe).
"Meridian.exe" --install-screensaver %1
set "RC=%errorlevel%"
echo.
pause
exit /b %RC%
