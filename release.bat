@echo off
rem Cron - hazir kurulum zip paketlerini olusturur:
rem   dist\Cron-v<version>-larp.zip
rem   dist\Cron-v<version>-victory-darner.zip
setlocal EnableExtensions
cd /d "%~dp0"
echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

set "VER="
for /f "tokens=3" %%V in ('findstr /c:"KEROSENE_VERSION_STRING" src\version.h') do set "VER=%%~V"
if not defined VER (echo src\version.h icinden surum okunamadi & goto fail)
echo Cron v%VER%

cmd /d /c "build.bat < nul"
if errorlevel 1 goto fail
if not exist build\Cron.asi (echo build\Cron.asi bulunamadi & goto fail)
if not exist build\CronAktifEt.exe (echo build\CronAktifEt.exe bulunamadi & goto fail)

if "%VICEHOOK_DLL%"=="" set "VICEHOOK_DLL=%~dp0build\ViceHook.dll"
if not exist "%VICEHOOK_DLL%" (
  echo ViceHook.dll bulunamadi: %VICEHOOK_DLL%
  goto fail
)
if "%VICEHOOK_LOADER%"=="" set "VICEHOOK_LOADER=%~dp0build\xinput1_4.dll"
if not exist "%VICEHOOK_LOADER%" (
  echo xinput1_4.dll bulunamadi: %VICEHOOK_LOADER%
  goto fail
)

set "NAME=Cron-v%VER%-victory-darner"
set "LNAME=Cron-v%VER%-larp"
set "STAGE=%~dp0dist\%NAME%"
set "LSTAGE=%~dp0dist\%LNAME%"
for %%D in ("%STAGE%" "%LSTAGE%") do if exist "%%~D" rmdir /s /q "%%~D"
for %%Z in ("dist\%NAME%.zip" "dist\%LNAME%.zip") do if exist "%%~Z" del /q "%%~Z"

mkdir "%STAGE%\mods\Cron" "%STAGE%\licenses" || goto fail
copy /y build\Cron.asi "%STAGE%\mods\" >nul || goto fail
copy /y "%VICEHOOK_DLL%" "%STAGE%\mods\ViceHook.dll" >nul || goto fail
xcopy /e /i /q /y data "%STAGE%\mods\Cron" >nul || goto fail
copy /y build\CronAktifEt.exe "%STAGE%\" >nul || goto fail
copy /y Cron-AktifEt.cmd "%STAGE%\" >nul || goto fail
copy /y KURULUM.txt "%STAGE%\" >nul || goto fail
copy /y CHANGELOG.md "%STAGE%\CHANGELOG.md" >nul || goto fail
copy /y LICENSE "%STAGE%\licenses\Cron-LICENSE.txt" >nul || goto fail
copy /y LICENSE "%STAGE%\licenses\Kerosene-LICENSE.txt" >nul || goto fail
copy /y sdk\vicehook\LICENSE "%STAGE%\licenses\ViceHook-LICENSE.txt" >nul || goto fail
copy /y sdk\vicehook\NOTICE.md "%STAGE%\licenses\ViceHook-NOTICE.md" >nul || goto fail
copy /y release\THIRD-PARTY.txt "%STAGE%\licenses\THIRD-PARTY.txt" >nul || goto fail

xcopy /e /i /q /y "%STAGE%" "%LSTAGE%" >nul || goto fail
mkdir "%LSTAGE%\bin" || goto fail
copy /y "%VICEHOOK_LOADER%" "%LSTAGE%\bin\xinput1_4.dll" >nul || goto fail
copy /y Cron-KaliciKur.cmd "%LSTAGE%\" >nul || goto fail
copy /y Cron-3DMotorKur.cmd "%LSTAGE%\" >nul || goto fail
copy /y Cron-Kaldir.cmd "%LSTAGE%\" >nul || goto fail

tar -a -c -f "%~dp0dist\%NAME%.zip" -C "%STAGE%" KURULUM.txt CHANGELOG.md Cron-AktifEt.cmd CronAktifEt.exe mods licenses || goto fail
tar -a -c -f "%~dp0dist\%LNAME%.zip" -C "%LSTAGE%" KURULUM.txt CHANGELOG.md Cron-AktifEt.cmd Cron-KaliciKur.cmd Cron-3DMotorKur.cmd Cron-Kaldir.cmd CronAktifEt.exe bin mods licenses || goto fail

for %%N in ("%NAME%" "%LNAME%") do (
  powershell -NoProfile -Command "$s=[IO.File]::OpenRead('%~dp0dist\%%~N.zip'); try { $h=[BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($s)).Replace('-','').ToLower(); '%%~N.zip  sha256:'+$h } finally { $s.Dispose() }" || goto fail
)

echo.
echo Hazir: dist\%NAME%.zip ve dist\%LNAME%.zip
goto done

:fail
echo.
echo Paketleme basarisiz oldu.
set "FAILED=1"

:done
if defined PAUSE_AT_END pause
if defined FAILED exit /b 1
exit /b 0
