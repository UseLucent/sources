@echo off
setlocal EnableDelayedExpansion

title Clarity V3 Installer

cd /d "%~dp0"

:: Check for Python 3.10
py -3.10 --version >nul 2>&1
if %errorlevel% equ 0 (
    echo Python 3.10 found. Launching installer GUI...
    py -3.10 "installer\install.py"
    exit /b 0
)

:: Check for python3.10 specifically
python3.10 --version >nul 2>&1
if %errorlevel% equ 0 (
    echo Python 3.10 found. Launching installer GUI...
    python3.10 "installer\install.py"
    exit /b 0
)

:: Python 3.10 not found. Install it silently.
echo Python 3.10.5 not found. Downloading and installing...

if not exist "installer\redist" mkdir "installer\redist"

if not exist "installer\redist\python-3.10.5-amd64.exe" (
    echo Downloading Python 3.10.5 installer...
    curl -L -o "installer\redist\python-3.10.5-amd64.exe" "https://www.python.org/ftp/python/3.10.5/python-3.10.5-amd64.exe"
    if %errorlevel% neq 0 (
        echo Failed to download Python. Please check your internet connection.
        pause
        exit /b 1
    )
)

echo Installing Python 3.10.5 silently...
"installer\redist\python-3.10.5-amd64.exe" /quiet InstallAllUsers=0 PrependPath=1 Include_test=0 Include_doc=0 Include_debug=0

if %errorlevel% neq 0 (
    echo Python installation failed.
    pause
    exit /b 1
)

echo Python 3.10.5 installed. Relaunching installer in a new shell to refresh PATH...
start "Clarity V3 Installer" /wait cmd /c "py -3.10 ""installer\install.py"""

exit /b 0
