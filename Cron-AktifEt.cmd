@echo off
chcp 65001 >nul
title Cron v1.2.0 - Canli Mod Menu Aktif Edici (TR)
cd /d "%~dp0"
if exist "CronAktifEt.exe" (
    "CronAktifEt.exe" %*
) else if exist "build\CronAktifEt.exe" (
    "build\CronAktifEt.exe" "%~dp0mods\ViceHook.dll" %*
) else (
    echo [HATA] CronAktifEt.exe bulunamadi!
    echo Lutfen hazir surum zip'ini indirin veya once build.bat calistirin.
)
echo.
pause
