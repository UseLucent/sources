@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

py -3.10 main_newgui.py

pause
