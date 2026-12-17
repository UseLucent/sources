@echo off
setlocal
title clarity gui preview
cd /d "%~dp0.."

echo [..] building (incremental)...
"C:\Program Files\CMake\bin\cmake.exe" --build build\vs --config Debug --target clarity_gui >nul 2>&1
if errorlevel 1 (
    echo [ERROR] build failed - run it directly to see why:
    echo         "C:\Program Files\CMake\bin\cmake.exe" --build build\vs --config Debug --target clarity_gui
    pause
    exit /b 1
)

echo [..] launching. Esc closes, drag the top strip to move, nav switches pages.
echo      (this window stays open; close it when you are done)
build\vs\bin\Debug\clarity_gui.exe
