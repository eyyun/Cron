@echo off
chcp 65001 >nul
setlocal EnableExtensions
title Cron v1.2.2 - Kaldirici
cd /d "%~dp0"

echo.
echo  ========================================================
echo   CRON v1.2.2 - Kaldirma Araci
echo  ========================================================
echo.

set "TARGET="
if exist "%~dp0bin\larp.exe" set "TARGET=%~dp0"
if not defined TARGET if exist "X:\larp\bin\larp.exe" set "TARGET=X:\larp"
if not defined TARGET set /p "TARGET= larp klasorunun tam yolunu yaz: "
set "TARGET=%TARGET:"=%"
if "%TARGET:~-1%"=="\" set "TARGET=%TARGET:~0,-1%"

echo  Kaldirilacak klasor: %TARGET%
if exist "%TARGET%\bin\xinput1_4.dll" del /f /q "%TARGET%\bin\xinput1_4.dll" && echo  [-] bin\xinput1_4.dll silindi.
if exist "%TARGET%\mods\Cron.asi" del /f /q "%TARGET%\mods\Cron.asi" && echo  [-] mods\Cron.asi silindi.
if exist "%TARGET%\mods\ViceHook.dll" del /f /q "%TARGET%\mods\ViceHook.dll" && echo  [-] mods\ViceHook.dll silindi.
if exist "%TARGET%\mods\Cron" rmdir /s /q "%TARGET%\mods\Cron" && echo  [-] mods\Cron\ klasoru silindi.
if exist "%TARGET%\bin\larp.exe.cron-orig" (
    copy /y "%TARGET%\bin\larp.exe.cron-orig" "%TARGET%\bin\larp.exe" >nul && del /f /q "%TARGET%\bin\larp.exe.cron-orig" && echo  [-] Orijinal larp.exe yedekten geri yuklendi.
)

echo.
echo  [TAMAM] Cron temiz sekilde kaldirildi. larp dosyalari orijinal halinde birakildi.
echo.
pause
