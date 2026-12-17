@echo off
setlocal
title clarity - generate Visual Studio solution
cd /d "%~dp0.."

echo ============================================================
echo   Generates Clarity.sln for Visual Studio 2022 and opens it
echo ============================================================
echo.

:: --- prerequisites ---------------------------------------------------------
set "CMAKE=C:\Program Files\CMake\bin\cmake.exe"
if not exist "%CMAKE%" (
    where cmake >nul 2>&1
    if errorlevel 1 (
        echo [ERROR] CMake not found. Install it, or fix the path at the top of this script.
        echo         It must be the Windows CMake, not the one devkitPro ships.
        pause
        exit /b 1
    )
    set "CMAKE=cmake"
)

set "VSWWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWWHERE%" (
    echo [ERROR] Visual Studio not found ^(vswhere missing^).
    echo         Install VS 2022 with the "Desktop development with C++" workload.
    pause
    exit /b 1
)
for /f "delims=" %%i in ('"%VSWWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSPATH=%%i"
if not defined VSPATH (
    echo [ERROR] No Visual Studio install with the C++ toolset found.
    echo         Add the "Desktop development with C++" workload in the VS installer.
    pause
    exit /b 1
)

:: --- dependencies ----------------------------------------------------------
if not exist "third_party\vcpkg\vcpkg.exe" goto :deps
if not exist "third_party\Qt\6.8.3\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake" goto :deps
if not exist "third_party\onnxruntime\include\onnxruntime_cxx_api.h" goto :deps
goto :configure

:deps
echo [..] first run - fetching pinned dependencies (Qt 6.8.3, onnxruntime 1.23.0, vcpkg)
echo      this takes a while once, then never again
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\fetch-deps.ps1"
if errorlevel 1 (
    echo [ERROR] dependency fetch failed - see the output above.
    pause
    exit /b 1
)

:configure
if not exist "oracle\source\main.py" (
    echo [..] initialising the oracle submodule
    git submodule update --init --recursive
)

echo [..] generating the solution...
"%CMAKE%" --preset vs
if errorlevel 1 (
    echo.
    echo [ERROR] configure failed. Usually one of:
    echo   - dependencies missing: run tools\fetch-deps.ps1
    echo   - a stale build dir: delete build\vs and run this again
    pause
    exit /b 1
)

:: keep the name people expect
if exist "build\vs\clarity_v3_cpp.sln" copy /y "build\vs\clarity_v3_cpp.sln" "Clarity.sln" >nul 2>&1

echo.
echo [OK] Solution: %CD%\build\vs\clarity_v3_cpp.sln
echo      Startup project is clarity_gui - press F5.
echo      Configs: Debug (MSVC) and RelWithDebInfo. Build the `clarity_gui` target to run.
echo.
start "" "build\vs\clarity_v3_cpp.sln"
endlocal
