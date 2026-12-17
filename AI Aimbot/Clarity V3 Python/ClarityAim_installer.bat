@echo off
setlocal
title Clarity V3 - ClarityAim Setup
cd /d "%~dp0"
if not exist "redist" mkdir redist

echo ============================================================
echo   Clarity V3 - ClarityAim input method setup
echo   Installs the virtual USB driver the ClarityAim method needs.
echo ============================================================
echo.
echo ClarityAim is OPTIONAL - only needed if you pick the "clarityaim"
echo input backend in Clarity. If you use sendinput or the DS4 method
echo you do NOT need this. Run installs.bat for the everyday deps.
echo.
echo hc.dll already ships next to Clarity.exe, so there is nothing to
echo download for that - this only sets up the driver.
echo.
pause
echo.

:: ---------------------------------------------------------
:: Virtual USB driver - INTERACTIVE (kernel-mode). We download the pinned
:: STABLE build and launch its own signed installer. We deliberately do NOT
:: silently install it or touch driver-signature / test-signing settings;
:: those are yours to approve. The newest build has a known BSOD bug, so we
:: pin the last known-good version.
:: ---------------------------------------------------------
sc query usbip2_ude >nul 2>&1
if %errorlevel%==0 (
    echo [OK] ClarityAim driver already installed - you're ready.
    goto :done
)

echo [INFO] This is a KERNEL USB driver. Read this first:
echo    - Create a System Restore point before installing ^(recommended^).
echo    - The official build is signed. If Windows rejects it as unsigned you
echo      may need Test Signing mode: bcdedit /set testsigning on ^(+ reboot^).
echo      THIS SCRIPT WILL NOT change that - it is a security setting you own.
echo    - Installing restarts USB 3.0 hubs and needs a REBOOT afterward.
echo.
set "DRIVER_URL=https://github.com/vadimgrn/usbip-win2/releases/download/v.0.9.7.7/USBip-0.9.7.7-x64.exe"
if not exist "redist\ca_driver.exe" curl -L -o "redist\ca_driver.exe" "%DRIVER_URL%"
if not exist "redist\ca_driver.exe" (
    echo [ERROR] Driver download failed. Check your internet connection.
    pause
    exit /b 1
)
choice /c YN /m "Launch the driver installer now"
if errorlevel 2 goto :skipdrv
echo [..] Launching the driver installer ^(approve the UAC prompt^)...
start "" /wait "redist\ca_driver.exe"
sc query usbip2_ude >nul 2>&1
if %errorlevel%==0 (
    echo [OK] ClarityAim driver detected.
) else (
    echo [WARN] Driver not detected yet - it usually finishes after a REBOOT.
)
echo.
echo [ACTION REQUIRED] Reboot your PC to finish the driver install.
goto :done

:skipdrv
echo [SKIP] Installer not launched. Run redist\ca_driver.exe manually when
echo        ready, then reboot.

:done
echo.
echo [DONE] After a reboot, pick the "clarityaim" backend in Clarity ^> Input.
pause
