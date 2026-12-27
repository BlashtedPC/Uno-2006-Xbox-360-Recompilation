@echo off
setlocal
title UNO (2006) VR
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0Start UNO VR.ps1"
set "UNO_VR_EXIT=%ERRORLEVEL%"
if not "%UNO_VR_EXIT%"=="0" (
  echo.
  pause
)
exit /b %UNO_VR_EXIT%
