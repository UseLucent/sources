@echo off
setlocal
title clarity - regenerate Qt moc
cd /d "%~dp0.."

:: moc output is committed so a plain build never needs this. Run it after editing any header
:: that declares Q_OBJECT (currently client\gui\widgets.h), then rebuild.

set "MOC=third_party\Qt\6.8.3\msvc2022_64\bin\moc.exe"
if not exist "%MOC%" (
    echo [ERROR] %MOC% missing - run tools\fetch-deps.ps1
    pause
    exit /b 1
)

if not exist "client\gui\gen" mkdir "client\gui\gen"

"%MOC%" -I"client" ^
  -I"third_party\Qt\6.8.3\msvc2022_64\include" ^
  -I"third_party\Qt\6.8.3\msvc2022_64\include\QtCore" ^
  -I"third_party\Qt\6.8.3\msvc2022_64\include\QtGui" ^
  -I"third_party\Qt\6.8.3\msvc2022_64\include\QtWidgets" ^
  -I"third_party\vcpkg_installed\x64-windows\include" ^
  "client\gui\widgets.h" -o "client\gui\gen\widgets_moc.cpp"

if errorlevel 1 (
    echo [ERROR] moc failed.
    pause
    exit /b 1
)
echo [OK] client\gui\gen\widgets_moc.cpp regenerated - rebuild now.
pause
