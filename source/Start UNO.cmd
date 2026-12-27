@echo off
setlocal
title UNO (2006) Standalone
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0standalone-build.ps1"
set "UNO_EXIT=%ERRORLEVEL%"
if not "%UNO_EXIT%"=="0" (
  echo.
  echo UNO setup or launch ended with code %UNO_EXIT%.
  pause
)
exit /b %UNO_EXIT%
