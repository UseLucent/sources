@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

py -3.10 -c "import main; main.main()"

pause
