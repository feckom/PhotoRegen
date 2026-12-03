@echo off
setlocal

set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"

if not exist "%ROOT_DIR%\.cache\tmp" mkdir "%ROOT_DIR%\.cache\tmp"

set "TMP=%ROOT_DIR%\.cache\tmp"
set "TEMP=%ROOT_DIR%\.cache\tmp"
set "HF_HOME=%ROOT_DIR%\.cache\hf"
set "CACHE_DIR=%ROOT_DIR%\.cache"
set "PATH=%ROOT_DIR%\bin;%PATH%"

if not exist "%ROOT_DIR%\PhotoRegen.exe" (
    echo [PhotoRegen] PhotoRegen.exe not found. Running build.bat...
    call "%ROOT_DIR%\build.bat"
    if errorlevel 1 exit /b 1
)

echo [PhotoRegen] Launching PhotoRegen.exe...
start "" "%ROOT_DIR%\PhotoRegen.exe"
exit /b 0
