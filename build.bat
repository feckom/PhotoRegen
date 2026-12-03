@echo off
setlocal enabledelayedexpansion

rem Always work relative to the folder this script lives in (portability).
cd /d "%~dp0"
if errorlevel 1 (
    echo [ERROR] Cannot switch to script folder.
    exit /b 1
)

rem --- Locate MinGW-w64 toolchain ---
rem Preferred: C:\Bin\mingw64 (per AGENTS.md). Fallback: MSYS2 install. Last resort: PATH.
set "MINGW_BIN="
if exist "C:\Bin\mingw64\bin\g++.exe" set "MINGW_BIN=C:\Bin\mingw64\bin"
if not defined MINGW_BIN if exist "C:\msys64\mingw64\bin\g++.exe" set "MINGW_BIN=C:\msys64\mingw64\bin"
if defined MINGW_BIN (
    set "PATH=%MINGW_BIN%;%PATH%"
    echo [PhotoRegen] Using toolchain: %MINGW_BIN%
) else (
    where g++ >nul 2>&1
    if errorlevel 1 (
        echo [ERROR] MinGW-w64 g++ not found. Expected C:\Bin\mingw64\bin or add g++ to PATH.
        exit /b 1
    )
)

if not exist ".cache\build" mkdir ".cache\build"
if not exist "bin" mkdir "bin"
if not exist ".cache\tmp" mkdir ".cache\tmp"

echo [PhotoRegen] Compiling resources...
windres src\app.rc -O coff -o .cache\build\app.res
if errorlevel 1 (
    echo [ERROR] windres failed.
    exit /b 1
)

echo [PhotoRegen] Compiling C++17 Win32 application...
g++ -std=c++17 -O2 -Wall -Wextra -municode -mwindows -static ^
    src\main.cpp ^
    src\vram_detector.cpp ^
    src\model_manifest.cpp ^
    src\downloader.cpp ^
    src\backend_installer.cpp ^
    src\inference.cpp ^
    src\image_canvas.cpp ^
    src\postprocess.cpp ^
    .cache\build\app.res ^
    -o .cache\build\PhotoRegen.exe ^
    -lcomctl32 -lcomdlg32 -lshell32 -ldwmapi -luxtheme -ldxgi -lgdiplus -lwinhttp -lole32 -luuid -lwindowscodecs

if errorlevel 1 (
    echo [ERROR] g++ compilation failed.
    exit /b 1
)

copy /Y ".cache\build\PhotoRegen.exe" "PhotoRegen.exe" >nul
if errorlevel 1 (
    echo [ERROR] Could not copy PhotoRegen.exe to project root ^(is it running?^).
    exit /b 1
)
echo [PhotoRegen] Build succeeded: PhotoRegen.exe
call "%~dp0autocommit.bat"
exit /b 0
