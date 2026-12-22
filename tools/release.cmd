@echo off
rem Полная сборка: программа + установщик в папке release
call "%~dp0build.cmd" || exit /b 1
set ISCC=ISCC.exe
for %%d in ("%LOCALAPPDATA%\Programs\Inno Setup 7" "%ProgramFiles(x86)%\Inno Setup 7" "%ProgramFiles%\Inno Setup 7") do if exist "%%~d\ISCC.exe" set ISCC="%%~d\ISCC.exe"
%ISCC% /Q "%~dp0..\installer\setup.iss" || exit /b 2
echo RELEASE OK
