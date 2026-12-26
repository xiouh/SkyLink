@echo off
rem Builds SkyLink.exe with Visual Studio 2022. Double-click it, or run it from anywhere.
rem "build.bat auto" is what SkyLink runs itself when the source changed: no tests, no waiting for a key.
setlocal
set "AUTO=%~1"
title SkyLink: building the new version
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto novs
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || goto failed
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl || goto failed
if defined AUTO (cmake --build build --target SkyLink SkyTextures || goto failed) else (cmake --build build || goto failed)
if defined AUTO goto install
echo.
echo Testing...
build\link_test.exe >build\link_test.txt || (type build\link_test.txt & goto failed)
build\pad_test.exe >build\pad_test.txt || (type build\pad_test.txt & goto failed)
build\together_test.exe >build\together_test.txt || (type build\together_test.txt & goto failed)
build\portable_test.exe >build\portable_test.txt || (type build\portable_test.txt & goto failed)
build\bundle_test.exe >build\bundle_test.txt || (type build\bundle_test.txt & goto failed)
echo The tests passed.
:install
rem The new exe puts itself in place, also when the old one is open, and brings the old one back if that fails.
start "" /wait build\SkyLink.exe --install
if errorlevel 1 goto inuse
if defined AUTO exit /b 0
echo Done: "%~dp0SkyLink.exe"
pause
exit /b 0
:inuse
echo SkyLink.exe couldn't be replaced. Close every SkyLink window and try again.
if not defined AUTO pause
exit /b 1
:novs
echo Visual Studio 2022 with "Desktop development with C++" wasn't found.
if not defined AUTO pause
exit /b 1
:failed
echo.
echo It didn't work. The first line with "error" or "FAIL" above says why.
if not defined AUTO pause
exit /b 1
