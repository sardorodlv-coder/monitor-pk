@echo off
rem Проверка на макете панели Windows 10 + формулы температуры AMD. Установленная программа на это время закрывается
chcp 65001 >nul
set VSW="%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`%VSW% -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS echo Нужны Visual Studio Build Tools с C++ и Windows SDK 10.0.26100 & exit /b 9
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
set O=%TEMP%\mpkbuild
cd /d "%~dp0..\src"
cl /nologo /utf-8 /std:c++20 /O2 /EHsc /MT /DUNICODE /D_UNICODE mock_taskbar.cpp /Fo%O%\ /Fe%O%\mock.exe /link user32.lib gdi32.lib || exit /b 1
echo int DecodeSelfTest(); int main() { return DecodeSelfTest(); } > "%O%\st.cpp"
cl /nologo /utf-8 /std:c++20 /O2 /EHsc /MT /DUNICODE /D_UNICODE /DMPK_SELFTEST /I. "%O%\st.cpp" service.cpp /Fo%O%\ /Fe%O%\selftest.exe /link user32.lib advapi32.lib shell32.lib ole32.lib || exit /b 2
"%O%\selftest.exe"
"C:\Program Files\Monitor PK\MonitorPK.exe" --stop
"%O%\mock.exe" "%~dp0..\build\MonitorPK.exe" "%O%\mock1.bmp" "%O%\mock2.bmp"
start "" "C:\Program Files\Monitor PK\MonitorPK.exe" --tray >nul 2>nul <nul
exit /b 0
