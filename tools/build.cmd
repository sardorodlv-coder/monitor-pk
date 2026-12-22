@echo off
rem Сборка Monitor PK: build\MonitorPK.exe и build\MonitorPKTap1.dll
chcp 65001 >nul
if not exist "%~dp0..\third_party\modules\IntelMSR.bin" powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0get_driver.ps1" || exit /b 8
set VSW="%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`%VSW% -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS echo Нужны Visual Studio Build Tools с C++ и Windows SDK 10.0.26100 & exit /b 9
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
set O=%TEMP%\mpkbuild\obj
if not exist "%O%" mkdir "%O%"
if not exist "%~dp0..\build" mkdir "%~dp0..\build"
cd /d "%~dp0..\src"
set F=/nologo /utf-8 /std:c++20 /O1 /Gy /Gw /GL /EHsc /MT /W3 /guard:cf /DUNICODE /D_UNICODE /DNDEBUG /D_WIN32_WINNT=0x0A00 /DNTDDI_VERSION=0x0A00000C
set L=/LTCG /OPT:REF /OPT:ICF /guard:cf /CETCOMPAT /INCREMENTAL:NO
rc /nologo /fo "%O%\app.res" app.rc || exit /b 1
rc /nologo /fo "%O%\tap.res" tap.rc || exit /b 1
cl %F% /Fo"%O%\\" main.cpp sensors.cpp service.cpp "%O%\app.res" /Fe"..\build\MonitorPK.exe" /link %L% /MANIFEST:NO /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib d2d1.lib dwrite.lib dwmapi.lib wtsapi32.lib || exit /b 2
if not "%1"=="exe" cl %F% /LD /Fo"%O%\\" tap.cpp "%O%\tap.res" /Fe"%O%\MonitorPKTap1.dll" /link %L% /DEF:tap.def /IMPLIB:"%O%\tap.lib" windowsapp.lib user32.lib ole32.lib || exit /b 3
rem модуль может быть открыт в проводнике: тогда остаётся прежний (tap.cpp изменился - меняем номер в имени)
copy /y "%O%\MonitorPKTap1.dll" "..\build\" >nul 2>nul || echo MonitorPKTap1.dll занят проводником, оставлен прежний
if not exist "..\build\MonitorPKTap1.dll" exit /b 4
echo BUILD OK
exit /b 0
