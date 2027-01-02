@echo off
rem Build Meridian-Setup-3.0.5.7.exe on Windows (64-bit, one file).
rem Needs what build.bat needs (MinGW-w64: g++ and windres on PATH) plus Python 3 (the "python" command) to pack the files.
rem Build Meridian.exe first (..\build.bat): the setup carries the folder above this one (Meridian.exe, README.txt, themes\, licenses\).
rem   build-setup.bat [app-folder] [licenses-folder]
setlocal
cd /d "%~dp0"
set APP=%~1
if "%APP%"=="" set APP=..
set LIC=%~2
if "%LIC%"=="" set LIC=%APP%\licenses
set BUILD=build
set FLAGS=-std=c++17 -O2 "-ffile-prefix-map=%CD%=." -Wall -Wextra -Wno-unused-parameter -Wno-delete-non-virtual-dtor -Wno-misleading-indentation -Wno-missing-field-initializers -Wno-cast-function-type -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00
rem (the same warnings as build.sh. Set MERIDIAN_WERROR=1 first to make any warning an error.)
if defined MERIDIAN_WERROR set FLAGS=%FLAGS% -Werror
if not exist %BUILD% mkdir %BUILD%
echo PACK payload
python pack.py "%APP%" "%LIC%" ..\src\scene_settings.cpp %BUILD% || goto :build_failed
set OBJS=
for %%f in (astro weather locate moonsprite gfx) do (
  echo CXX %%f.cpp
  g++ %FLAGS% -c ..\src\%%f.cpp -o %BUILD%\%%f.o || goto :build_failed
  call set OBJS=%%OBJS%% %BUILD%\%%f.o
)
for %%f in (install song setup_main) do (
  echo CXX %%f.cpp
  g++ %FLAGS% -c %%f.cpp -o %BUILD%\%%f.o || goto :build_failed
  call set OBJS=%%OBJS%% %BUILD%\%%f.o
)
echo RC setup.rc
copy /y %BUILD%\payload.bin . >nul
copy /y %BUILD%\notes.txt . >nul
windres -O coff -I . -I ..\src setup.rc %BUILD%\setup_rc.o || goto :build_failed
del /f /q payload.bin notes.txt 2>nul
echo DELAYLIBS
if not exist %BUILD%\delay mkdir %BUILD%\delay
set DLIBS=
for %%d in (d2d1 dwrite winhttp dwmapi ktmw32 winmm) do (
  dlltool -d ..\src\delay\%%d.def --output-delaylib %BUILD%\delay\lib%%d_delay.a || goto :build_failed
  call set DLIBS=%%DLIBS%% %BUILD%\delay\lib%%d_delay.a
)
echo LD Meridian-Setup-3.0.5.7.exe
g++ -static -mwindows -O2 -Wl,--no-insert-timestamp,--strip-all -o Meridian-Setup-3.0.5.7.exe %OBJS% %BUILD%\setup_rc.o %DLIBS% -ldelayimp -lwindowscodecs -lole32 -loleaut32 -luuid -lshell32 -lgdi32 -luser32 -ladvapi32 || goto :build_failed
echo Done: Meridian-Setup-3.0.5.7.exe
exit /b 0

:build_failed
if exist payload.bin del /f /q payload.bin 2>nul
if exist notes.txt del /f /q notes.txt 2>nul
exit /b 1
