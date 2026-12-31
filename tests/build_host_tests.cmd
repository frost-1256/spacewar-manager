@echo off
rem Builds and runs the host tests (x64, AddressSanitizer). Never touches a device.
rem   build_host_tests.cmd             all of them, and the pictures of every page in build\pictures
rem   build_host_tests.cmd logic_test  one of logic_test, ui_test
rem   build_host_tests.cmd app         only builds the x64 SpacewarManager.exe for app_test.py
setlocal
if not defined EWDK set "EWDK=H:"
if not defined EPI_BUILD_ENV call "%EWDK%\BuildEnv\SetupBuildEnv.cmd" amd64 >nul 2>&1
@echo off
set "KIT=%EWDK%\Program Files\Windows Kits\10"
set "VER=10.0.28000.0"
set "INCLUDE=%INCLUDE%;%KIT%\Include\%VER%\ucrt;%KIT%\Include\%VER%\um;%KIT%\Include\%VER%\shared;%KIT%\Include\%VER%\winrt"
set "LIB=%LIB%;%KIT%\Lib\%VER%\ucrt\x64;%KIT%\Lib\%VER%\um\x64"
for %%D in ("%~dp0..") do set "ROOT=%%~fD"
set "SYSTEM=user32.lib gdi32.lib advapi32.lib shell32.lib ole32.lib uuid.lib d2d1.lib dwrite.lib dwmapi.lib cfgmgr32.lib setupapi.lib hid.lib sensorsapi.lib windowscodecs.lib"
set "TESTS=%~1"
if not defined TESTS set "TESTS=logic_test ui_test"
for %%T in (%TESTS%) do call :run %%T || exit /b 1
echo HOST_TESTS_OK: %TESTS%
exit /b 0

:run
set "OUT=%ROOT%\build\test\%1"
if not exist "%OUT%" mkdir "%OUT%"
if "%1"=="app" (
  "%KIT%\bin\%VER%\x64\rc.exe" /nologo /I "%KIT%\Include\%VER%\um" /I "%KIT%\Include\%VER%\shared" /fo "%OUT%\manager.res" "%ROOT%\src\manager.rc" || exit /b 1
  cl /nologo /EHsc /W4 /WX /O2 /MT /bigobj /std:c++17 /permissive- /utf-8 /DUNICODE /D_UNICODE /Fo"%OUT%\\" /Fe"%OUT%\SpacewarManager.exe" "%ROOT%\src\manager.cxx" "%OUT%\manager.res" ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO kernel32.lib %SYSTEM% || exit /b 1
  exit /b 0
)
cl /nologo /EHsc /W4 /WX /O2 /Zi /MT /bigobj /fsanitize=address /std:c++17 /permissive- /utf-8 /DUNICODE /D_UNICODE /Fo"%OUT%\\" /Fd"%OUT%\\" /Fe"%OUT%\%1.exe" "%ROOT%\tests\%1.cxx" /link /INCREMENTAL:NO kernel32.lib %SYSTEM% || exit /b 1
if "%1"=="ui_test" (
  if not exist "%ROOT%\build\pictures" mkdir "%ROOT%\build\pictures"
  "%OUT%\%1.exe" "%ROOT%\build\pictures" || exit /b 1
) else (
  "%OUT%\%1.exe" || exit /b 1
)
exit /b 0
