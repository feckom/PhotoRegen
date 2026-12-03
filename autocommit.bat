@echo off
rem Commits all changes to the local repository. Optional argument: commit message.
cd /d "%~dp0"
if not exist ".git" exit /b 0
git add -A
git diff --cached --quiet
if not errorlevel 1 exit /b 0
set "MSG=%~1"
if not defined MSG set "MSG=Auto-commit after successful build"
git commit -q -m "%MSG%"
if errorlevel 1 (
    echo [WARN] Auto-commit failed.
) else (
    echo [PhotoRegen] Changes committed.
)
exit /b 0
