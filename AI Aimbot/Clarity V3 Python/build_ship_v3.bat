@echo off
setlocal enabledelayedexpansion
title Clarity V3 - Ship Build
cd /d "%~dp0"

py -3.10 --version >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Python 3.10 not found. Run install.bat first.
    pause
    exit /b 1
)

py -3.10 -m nuitka --version >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Nuitka not found. Run: py -3.10 -m pip install nuitka
    pause
    exit /b 1
)

:: locate vgamepad's ViGEmClient.dll on this machine (path is interpreter-derived,
:: so it works on any build box). vgamepad loads this DLL at import time; Nuitka's
:: package-data step skips .dll files, so we include it explicitly. NOTE: this is
:: the user-mode CLIENT lib and must ship inside the exe — it is NOT the same as
:: the ViGEmBus driver, which the user installs system-wide via installs.bat.
for /f "delims=" %%i in ('py -3.10 -c "import os,vgamepad;print(os.path.dirname(vgamepad.__file__))"') do set "VGDIR=%%i"
if not exist "%VGDIR%\win\vigem\client\x64\ViGEmClient.dll" (
    echo [ERROR] ViGEmClient.dll not found under "%VGDIR%". Run: py -3.10 -m pip install vgamepad
    pause
    exit /b 1
)

:: stamp this build so the app's startup log shows exactly which build it is
for /f "usebackq delims=" %%t in (`powershell -NoProfile -Command "Get-Date -Format 'yyyy-MM-dd HH:mm'"`) do set "BUILDSTAMP=%%t"
>"source\_buildstamp.py" echo BUILD_STAMP = "%BUILDSTAMP%"
echo [..] Build stamp: %BUILDSTAMP%

cd source
echo [..] Compiling Clarity V3 (this takes a few minutes)...
py -3.10 -m nuitka --standalone --mingw64 --assume-yes-for-downloads --remove-output ^
    --enable-plugin=pyside6 --windows-console-mode=disable ^
    --include-package=vgamepad --include-package-data=vgamepad ^
    --include-data-files="%VGDIR%\win\vigem\client\x64\ViGEmClient.dll=vgamepad/win/vigem/client/x64/ViGEmClient.dll" ^
    --include-data-files="%VGDIR%\win\vigem\client\x86\ViGEmClient.dll=vgamepad/win/vigem/client/x86/ViGEmClient.dll" ^
    --nofollow-import-to=torch --nofollow-import-to=torchvision ^
    --nofollow-import-to=torchaudio --nofollow-import-to=scipy ^
    --nofollow-import-to=matplotlib --nofollow-import-to=comtypes.tools ^
    --include-data-dir=extra=extra ^
    --include-data-dir=../assets=assets ^
    --company-name=clarity --product-name="Clarity V3" --file-version=3.0.0.0 ^
    --output-dir=../ship --output-filename=Clarity.exe ^
    main_newgui.py
if %errorlevel% neq 0 (
    echo [ERROR] Build failed.
    cd ..
    pause
    exit /b 1
)
cd ..

set DIST=ship\main_newgui.dist

:: never ship the dev key cache
if exist "%DIST%\extra\key.json" del /q "%DIST%\extra\key.json"

copy /y run.bat "%DIST%\run.bat" >nul
copy /y installs.bat "%DIST%\installs.bat" >nul
if exist "ClarityAim_installer.bat" copy /y ClarityAim_installer.bat "%DIST%\ClarityAim_installer.bat" >nul
if exist "%DIST%\viiper_installer.bat" del /q "%DIST%\viiper_installer.bat"

:: OpenCV's cv2.pyd hard-links Windows Media Foundation (MFPlat/MF/MFReadWrite),
:: which is absent on Windows "N" and debloated images -> cv2 fails to load.
:: Clarity never uses cv2 video I/O, so ship no-op stub DLLs next to cv2.pyd
:: (loaded from its own dir first) to satisfy those imports. Rebuild the stubs
:: from source\mf_stubs\*.c if the symbol set ever changes.
if exist "source\mf_stubs\mfplat.dll" (
    copy /y source\mf_stubs\mfplat.dll "%DIST%\cv2\mfplat.dll" >nul
    copy /y source\mf_stubs\mf.dll "%DIST%\cv2\mf.dll" >nul
    copy /y source\mf_stubs\mfreadwrite.dll "%DIST%\cv2\mfreadwrite.dll" >nul
    echo [OK] Media Foundation stubs copied - runs on debloated or N Windows.
) else (
    echo [WARN] source\mf_stubs DLLs missing - build will need Media Foundation on the target PC.
)

:: The ClarityAim input method needs hc.dll next to the exe. It's optional and
:: only used when the input backend is "clarityaim", so the build never fails on
:: its absence. Drop hc.dll in source\ (copied here) or source\extra\ (bundled
:: automatically by --include-data-dir=extra).
if exist "source\hc.dll" (
    copy /y source\hc.dll "%DIST%\hc.dll" >nul
    echo [OK] hc.dll bundled next to the exe - ClarityAim ready.
) else if exist "source\extra\hc.dll" (
    echo [OK] hc.dll found in extra\ - bundled via the extra data dir.
) else (
    echo [WARN] hc.dll not found - ClarityAim will be unavailable until you
    echo        drop hc.dll next to Clarity.exe.
)

echo.
echo [OK] Ship build ready:
echo   %DIST%\Clarity.exe
echo   run.bat                  - launcher
echo   installs.bat             - VC++ redist + Media Foundation + ViGEmBus driver
echo   ClarityAim_installer.bat - optional: driver for the ClarityAim method
pause
