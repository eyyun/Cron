@echo off
rem Cron - Cron.asi ve CronAktifEt.exe dosyalarini MSVC ile derler.
setlocal EnableExtensions
cd /d "%~dp0"

echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

if "%VICEHOOK_SDK%"=="" set "VICEHOOK_SDK=%~dp0sdk\vicehook"

where cl >nul 2>&1
if not errorlevel 1 goto have_cl
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
setlocal EnableDelayedExpansion
for /f "usebackq delims=" %%I in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
endlocal & set "VCVARS=%VCVARS%"
:no_vswhere
if not defined VCVARS for %%E in (Community Professional Enterprise BuildTools) do (
  if exist "%ProgramFiles%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
)
if not defined VCVARS (
  echo Visual Studio C++ derleyicisi bulunamadi.
  goto fail
)
echo Visual Studio x64 derleyicisi yukleniyor...
call "%VCVARS%" >nul
where cl >nul 2>&1
if errorlevel 1 goto fail
:have_cl

if not exist "%VICEHOOK_SDK%\inc\natives.h" (
  echo ViceHook SDK bulunamadi: %VICEHOOK_SDK%\inc\natives.h
  goto fail
)
if not exist build mkdir build

set "VHLIBDIR="
if exist "%VICEHOOK_SDK%\ViceHook.lib" set "VHLIBDIR=%VICEHOOK_SDK%"
if exist "%VICEHOOK_SDK%\lib\ViceHook.lib" set "VHLIBDIR=%VICEHOOK_SDK%\lib"
if defined VHLIBDIR goto have_lib
lib /nologo /machine:x64 /def:"%VICEHOOK_SDK%\ViceHook.def" /out:build\ViceHook.lib >nul
if errorlevel 1 goto fail
set "VHLIBDIR=%~dp0build"
:have_lib

echo [1/2] Cron.asi derleniyor...
cl /nologo /O2 /MT /LD /W0 /Ithird_party\minhook\include /c /Fobuild\ third_party\minhook\src\buffer.c third_party\minhook\src\hook.c third_party\minhook\src\trampoline.c third_party\minhook\src\hde\hde64.c
if errorlevel 1 goto fail
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%VICEHOOK_SDK%\inc" /Isrc /Ithird_party\minhook\include /Fobuild\ src\*.cpp build\buffer.obj build\hook.obj build\trampoline.obj build\hde64.obj /link /LIBPATH:"%VHLIBDIR%" ViceHook.lib user32.lib gdi32.lib d3d12.lib dxgi.lib d3dcompiler.lib windowscodecs.lib ole32.lib /OUT:build\Cron.asi
if errorlevel 1 goto fail

echo [2/2] CronAktifEt.exe (canli enjektor) derleniyor...
cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /Fobuild\ tools\CronAktifEt.cpp /link kernel32.lib /OUT:build\CronAktifEt.exe
if errorlevel 1 goto fail

echo.
echo Basarili! Olusturulan dosyalar:
echo   build\Cron.asi
echo   build\CronAktifEt.exe
goto done

:fail
echo.
echo Derleme basarisiz oldu.
set "BUILD_FAILED=1"

:done
if defined PAUSE_AT_END pause
if defined BUILD_FAILED exit /b 1
exit /b 0
