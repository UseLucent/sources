@echo off
setlocal EnableDelayedExpansion

title Clarity V3 Test - Setup

cd /d "%~dp0"

:: Check for Python 3.10
py -3.10 --version >nul 2>&1
if %errorlevel% equ 0 (
    echo Python 3.10 found.
    goto python_ok
)

python3.10 --version >nul 2>&1
if %errorlevel% equ 0 (
    echo Python 3.10 found.
    goto python_ok
)

:: Python 3.10 not found. Install it silently.
echo Python 3.10.5 not found. Downloading and installing...

if not exist "redist" mkdir "redist"

if not exist "redist\python-3.10.5-amd64.exe" (
    echo Downloading Python 3.10.5 installer...
    curl -L -o "redist\python-3.10.5-amd64.exe" "https://www.python.org/ftp/python/3.10.5/python-3.10.5-amd64.exe"
    if %errorlevel% neq 0 (
        echo Failed to download Python. Please check your internet connection.
        pause
        exit /b 1
    )
)

echo Installing Python 3.10.5 silently...
"redist\python-3.10.5-amd64.exe" /quiet InstallAllUsers=0 PrependPath=1 Include_test=0 Include_doc=0 Include_debug=0

if %errorlevel% neq 0 (
    echo Python installation failed.
    pause
    exit /b 1
)

echo Python 3.10.5 installed. Relaunching in a new shell to refresh PATH...
start "Clarity V3 Test Setup" /wait cmd /c ""%~f0""
exit /b 0

:python_ok

:: Install / upgrade pip packages
echo Installing Python packages...
py -3.10 -m pip install --upgrade pip
py -3.10 -m pip install -r requirements.txt

if %errorlevel% neq 0 (
    echo Failed to install Python packages.
    pause
    exit /b 1
)

:: Install Visual C++ Redistributable
echo Checking Visual C++ Redistributable...
set VC_INSTALLED=0
reg query "HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" /v Installed >nul 2>&1
if %errorlevel% equ 0 set VC_INSTALLED=1
reg query "HKLM\SOFTWARE\WOW6432Node\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" /v Installed >nul 2>&1
if %errorlevel% equ 0 set VC_INSTALLED=1

if %VC_INSTALLED% equ 1 (
    echo VC++ Redist already installed.
) else (
    echo Installing VC++ Redistributable...
    if not exist "redist" mkdir "redist"
    if not exist "redist\vc_redist.x64.exe" (
        curl -L -o "redist\vc_redist.x64.exe" "https://aka.ms/vs/17/release/vc_redist.x64.exe"
    )
    "redist\vc_redist.x64.exe" /quiet /norestart
    echo VC++ Redist installed.
)

:: Install ViGEmBus controller driver silently
echo Checking controller driver...
if exist "C:\Program Files\Nefarius Software Solutions\ViGEm Bus Driver\ViGEmBus.sys" (
    echo Controller driver already installed.
) else (
    echo Installing controller driver...
    if not exist "redist" mkdir "redist"
    if not exist "redist\ViGEmBus_1.22.0.exe" (
        curl -L -o "redist\ViGEmBus_1.22.0.exe" "https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe"
    )
    "redist\ViGEmBus_1.22.0.exe" /quiet /norestart
    echo Controller driver installed.
)

echo.
echo Setup complete. You can now run start.bat
echo.
pause
exit /b 0
