@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Meridian screen saver - remove
cd /d "%~dp0"

if not exist "Meridian.exe" (
  echo Meridian.exe was not found next to this file.
  echo Unzip the whole Meridian folder first, then run this again from inside it.
  echo.
  pause
  exit /b 1
)

rem Registry restore and file ownership checks run natively inside Meridian.exe via Win32 APIs.
"Meridian.exe" --remove-screensaver
set "RC=%errorlevel%"
echo.
pause
exit /b %RC%
