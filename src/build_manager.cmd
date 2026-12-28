@echo off
rem Builds and test-signs build\SpacewarManager.exe for ARM64. Set EWDK to the EWDK drive if it is not H:,
rem and CERT to the SHA-1 thumbprint of your certificate.
setlocal
if not defined EWDK set "EWDK=H:"
set "KIT=%EWDK%\Program Files\Windows Kits\10"
set "VER=10.0.28000.0"
if not defined CERT (
  echo Set CERT to your test-signing certificate SHA-1 thumbprint ^(CurrentUser\My^).
  exit /b 1
)
set "VC="
for /d %%D in ("%EWDK%\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\*") do set "VC=%%D"
if not defined VC (
  echo MSVC not found on %EWDK%
  exit /b 1
)
set "CL=" & set "_CL_=" & set "LINK=" & set "_LINK_=" & set "INCLUDE=" & set "LIB="
set "BIN=%VC%\bin\Hostx64\arm64"
set "PATH=%VC%\bin\Hostx64\x64;%PATH%"
set "SRC=%~dp0"
for %%D in ("%~dp0..") do set "ROOT=%%~fD"
set "OBJ=%ROOT%\build\obj"
set "EXE=%ROOT%\build\SpacewarManager.exe"
if not exist "%OBJ%" mkdir "%OBJ%"
del /q "%EXE%" >nul 2>&1

echo [1/3] compile
"%KIT%\bin\%VER%\x64\rc.exe" /nologo /I "%KIT%\Include\%VER%\um" /I "%KIT%\Include\%VER%\shared" /fo "%OBJ%\manager.res" "%SRC%manager.rc" || exit /b 1
"%BIN%\cl.exe" /nologo /c /W4 /WX /O2 /GS /Gy /Zi /MT /EHsc /utf-8 /std:c++17 /permissive- /external:W0 /D_ARM64_ /DARM64 /D_WIN64 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNTDDI_VERSION=0x0A00000C /DUNICODE /D_UNICODE ^
 /external:I "%VC%\include" /external:I "%KIT%\Include\%VER%\ucrt" /external:I "%KIT%\Include\%VER%\um" /external:I "%KIT%\Include\%VER%\shared" /external:I "%KIT%\Include\%VER%\winrt" ^
 /Fo"%OBJ%\manager.obj" /Fd"%OBJ%\manager_cl.pdb" "%SRC%manager.cxx" || exit /b 1

echo [2/3] link
"%BIN%\link.exe" /NOLOGO /WX /MACHINE:ARM64 /SUBSYSTEM:WINDOWS,10.00 /MANIFEST:NO /INCREMENTAL:NO /DYNAMICBASE /NXCOMPAT /RELEASE /DEBUG /OPT:REF /OPT:ICF ^
 /PDB:"%OBJ%\SpacewarManager.pdb" /OUT:"%EXE%" "%OBJ%\manager.obj" "%OBJ%\manager.res" /LIBPATH:"%VC%\lib\arm64" /LIBPATH:"%KIT%\Lib\%VER%\ucrt\arm64" /LIBPATH:"%KIT%\Lib\%VER%\um\arm64" ^
 kernel32.lib user32.lib advapi32.lib gdi32.lib shell32.lib ole32.lib uuid.lib d2d1.lib dwrite.lib dwmapi.lib cfgmgr32.lib setupapi.lib hid.lib sensorsapi.lib || exit /b 1

echo [3/3] sign
"%KIT%\bin\%VER%\x64\signtool.exe" sign /fd SHA256 /s My /sha1 %CERT% "%EXE%" || exit /b 1
echo BUILD_OK
