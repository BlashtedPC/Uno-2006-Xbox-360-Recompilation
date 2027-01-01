@echo off
set "TEMP=%~dp0..\..\tmp"
set "TMP=%TEMP%"
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
rc.exe /nologo /fo "%TEMP%\uno_prepare.res" "%~dp0uno_prepare.rc"
if errorlevel 1 exit /b 1
"C:\Program Files\LLVM\bin\clang++.exe" -std=c++23 -O2 -municode "%~dp0uno_tu5_prepare.cpp" "%TEMP%\uno_prepare.res" -o "%~dp0..\..\uno_2006_prepare.exe" -lwinhttp -lshell32 -lole32 -luser32 -lbcrypt -Xlinker /manifest:embed -Xlinker "/manifestinput:%~dp0uno_prepare.manifest"
exit /b %errorlevel%
