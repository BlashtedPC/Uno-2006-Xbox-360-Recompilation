@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0standalone-build.ps1" -RepairOnly
set "code=%errorlevel%"
if not "%code%"=="0" echo UNO verification or repair did not finish. Review the message above.
pause
exit /b %code%
