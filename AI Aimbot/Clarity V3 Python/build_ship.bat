@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

:: Verify Python 3.10
py -3.10 --version >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Python 3.10 not found. Run install.bat first.
    pause
    exit /b 1
)

cd /d "%~dp0ship"

echo Building Clarity V3 Ship runtime module...
py -3.10 -m nuitka --module main.py --output-dir=.. --mingw64 --assume-yes-for-downloads --remove-output

if %errorlevel% neq 0 (
    echo [ERROR] Build failed.
    pause
    exit /b 1
)

cd /d "%~dp0"

echo.
echo [OK] Build complete.
echo   - main.cp310-win_amd64.pyd
pause
