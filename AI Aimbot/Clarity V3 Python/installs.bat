@echo off
setlocal
title Clarity V3 - Dependencies
cd /d "%~dp0"
if not exist "redist" mkdir redist

:: ---------------------------------------------------------
:: Visual C++ 2015-2022 Redistributable (x64)
:: OpenCV (cv2) and onnxruntime link against vcruntime140/msvcp140.
:: Without it the app opens but the detection loop dies instantly with
:: "DLL load failed while importing cv2: The specified module could not
:: be found" (no FOV, blank neural viewer, no detections).
:: ---------------------------------------------------------
set "VC_OK="
reg query "HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" /v Installed >nul 2>&1 && set "VC_OK=1"
reg query "HKLM\SOFTWARE\WOW6432Node\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" /v Installed >nul 2>&1 && set "VC_OK=1"
if defined VC_OK (
    echo [OK] Visual C++ Redistributable already installed.
) else (
    if not exist "redist\vc_redist.x64.exe" curl -L -o "redist\vc_redist.x64.exe" "https://aka.ms/vs/17/release/vc_redist.x64.exe"
    if not exist "redist\vc_redist.x64.exe" (
        echo [ERROR] Visual C++ download failed. Check your internet connection.
        pause
        exit /b 1
    )
    echo [..] Installing Visual C++ Redistributable ^(approve the UAC prompt^)...
    "redist\vc_redist.x64.exe" /quiet /norestart
    echo [OK] Visual C++ Redistributable step done.
)

:: ---------------------------------------------------------
:: ViGEmBus driver (needed for the ds4_rewasd aim method)
:: ---------------------------------------------------------
if exist "C:\Program Files\Nefarius Software Solutions\ViGEm Bus Driver\ViGEmBus.sys" (
    echo [OK] ViGEmBus driver already installed.
) else (
    if not exist "redist\ViGEmBus_1.22.0.exe" curl -L -o "redist\ViGEmBus_1.22.0.exe" "https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe"
    if not exist "redist\ViGEmBus_1.22.0.exe" (
        echo [ERROR] ViGEmBus download failed. Check your internet connection.
        pause
        exit /b 1
    )
    echo [..] Installing ViGEmBus ^(approve the UAC prompt^)...
    "redist\ViGEmBus_1.22.0.exe" /quiet /norestart
    if exist "C:\Program Files\Nefarius Software Solutions\ViGEm Bus Driver\ViGEmBus.sys" (
        echo [OK] ViGEmBus driver installed.
    ) else (
        echo [WARN] Could not confirm ViGEmBus. If the DS4 method fails, run
        echo        redist\ViGEmBus_1.22.0.exe manually.
    )
)

:: ---------------------------------------------------------
:: HidHide driver (per-app device hiding for the DS4 / controller passthrough).
:: Lets Clarity read your real (or reWASD) controller while HIDING it from the
:: game, so the game sees only the one virtual pad Clarity emits. Free, by
:: Nefarius (same author as ViGEmBus). NOTE: it hides nothing until you
:: configure it in HidHideClient after install (see the printout below).
:: ---------------------------------------------------------
if exist "C:\Program Files\Nefarius Software Solutions\HidHide" (
    echo [OK] HidHide already installed.
) else (
    if not exist "redist\HidHide_1.5.230_x64.exe" curl -L -o "redist\HidHide_1.5.230_x64.exe" "https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe"
    if not exist "redist\HidHide_1.5.230_x64.exe" (
        echo [ERROR] HidHide download failed. Check your internet connection.
        pause
        exit /b 1
    )
    echo [..] Installing HidHide ^(approve the UAC prompt^)...
    "redist\HidHide_1.5.230_x64.exe" /quiet /norestart
    if exist "C:\Program Files\Nefarius Software Solutions\HidHide" (
        echo [OK] HidHide installed ^(reboot recommended^).
    ) else (
        echo [WARN] Could not confirm HidHide. Run redist\HidHide_1.5.230_x64.exe manually.
    )
    echo     After reboot, open HidHideClient and:
    echo       1^) Applications tab: add this Clarity.exe to the allowlist
    echo       2^) tick "Enable device hiding"
    echo       3^) Devices tab: tick the controller you want hidden from the game
)

:: ---------------------------------------------------------
:: ClarityAim's virtual USB driver lives in its own installer because it pulls a
:: kernel driver and may touch driver-signing settings. Only needed for the
:: "clarityaim" input method - most users can ignore it.
:: ---------------------------------------------------------
sc query usbip2_ude >nul 2>&1
if %errorlevel%==0 (
    echo [OK] ClarityAim driver present ^(method available^).
) else (
    echo [INFO] ClarityAim method not set up ^(optional^). To enable it, run
    echo        ClarityAim_installer.bat - it installs the driver it needs.
)

:: ---------------------------------------------------------
:: Windows Media Foundation (OpenCV / cv2 links MFPlat + MF + MFReadWrite).
:: Absent on Windows "N" editions and debloated / "gaming" Windows images, which
:: makes cv2 fail to load with "DLL load failed ... The specified module could
:: not be found" (the detection loop dies instantly).
:: ---------------------------------------------------------
if exist "%SystemRoot%\System32\mfplat.dll" (
    echo [OK] Windows Media Foundation present.
) else (
    echo.
    echo [WARN] Windows Media Foundation is MISSING on this PC.
    echo        OpenCV needs it, so the detection loop will crash with a cv2
    echo        "DLL load failed" error until it is installed. This happens on
    echo        Windows "N" editions and debloated Windows images.
    echo        FIX: Settings ^> System ^> Optional features ^> Add a feature,
    echo             then install "Media Feature Pack".
    echo        Or run this in an ADMIN terminal:
    echo          DISM /Online /Add-Capability /CapabilityName:Media.MediaFeaturePack~~~~0.0.1.0
    echo.
    pause
)

:: ---------------------------------------------------------
:: Python requirements (only needed when running from source,
:: NOT needed for the compiled Clarity.exe)
:: ---------------------------------------------------------
py -3.10 --version >nul 2>&1
if errorlevel 1 (
    echo [SKIP] Python 3.10 not found - skipping pip requirements ^(not needed for Clarity.exe^).
) else (
    if exist "requirements.txt" (
        echo [..] Installing python requirements...
        py -3.10 -m pip install -r requirements.txt
        echo [OK] Requirements installed.
    )
)

echo.
echo [DONE]
pause
