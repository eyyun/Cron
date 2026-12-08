@echo off
chcp 65001 >nul
setlocal EnableExtensions
title Cron v1.2.2 - Kalici Kurulum (larp / GIMZZY)
cd /d "%~dp0"

echo.
echo  ========================================================
echo   CRON v1.2.2 - Kalici Kurulum (Her Acilista Otomatik)
echo  ========================================================
echo.

set "TARGET="
if exist "%~dp0bin\larp.exe" set "TARGET=%~dp0"
if not defined TARGET if exist "X:\larp\bin\larp.exe" set "TARGET=X:\larp"

if defined TARGET (
    echo  larp klasoru bulundu: %TARGET%
    set /p "ANS= Bu klasore kurulsun mu? (E/h, Enter=Evet): "
    if /i "%ANS%"=="h" set "TARGET="
)

:ask_dir
if not defined TARGET (
    set /p "TARGET= larp klasorunun tam yolunu yaz (ornek: C:\larp veya X:\larp): "
)
set "TARGET=%TARGET:"=%"
if "%TARGET:~-1%"=="\" set "TARGET=%TARGET:~0,-1%"

if not exist "%TARGET%\bin\larp.exe" (
    echo  [UYARI] "%TARGET%\bin\larp.exe" bulunamadi! Dogru larp klasorunu secin.
    set "TARGET="
    goto ask_dir
)

if not exist "%~dp0bin\xinput1_4.dll" (
    echo  [HATA] bin\xinput1_4.dll bulunamadi! Hazir surum paketinden calistirin.
    pause
    exit /b 1
)
if not exist "%~dp0mods\ViceHook.dll" (
    echo  [HATA] mods\ViceHook.dll bulunamadi!
    pause
    exit /b 1
)
if not exist "%~dp0mods\Cron.asi" (
    echo  [HATA] mods\Cron.asi bulunamadi!
    pause
    exit /b 1
)

echo.
echo  Dosyalar kopyalaniyor -> "%TARGET%"...
if not exist "%TARGET%\mods" mkdir "%TARGET%\mods"

copy /y "%~dp0bin\xinput1_4.dll" "%TARGET%\bin\xinput1_4.dll" >nul
copy /y "%~dp0mods\ViceHook.dll" "%TARGET%\mods\ViceHook.dll" >nul
copy /y "%~dp0mods\Cron.asi" "%TARGET%\mods\Cron.asi" >nul
xcopy /e /i /y "%~dp0mods\Cron" "%TARGET%\mods\Cron" >nul

if exist "%TARGET%\mods\Kerosene.asi" (
    echo.
    echo  [BILGI] Eski Kerosene.asi bulundu. Cift calismayi onlemek icin yedekleniyor...
    move /y "%TARGET%\mods\Kerosene.asi" "%TARGET%\mods\Kerosene.asi.bak" >nul
)

echo.
echo  [4/4] Gelismis Katman 1 [Derinlik + HDR] larp.exe kontrolu ^(opsiyonel^)...
echo   Bilgi: Cron v1.2.2 modifiyesiz larp ve Gimzzy'de de 3D modelleri
echo   otomatik cizer. Istersen opsiyonel olarak Katman 1 larp.exe de kurabilirsin.
set /p "OPT3D= Opsiyonel Katman 1 [Derinlik + HDR] kurulumu acilsin mi? [e/H, Enter=Hayir]: "
if /i "%OPT3D%"=="e" if exist "%~dp0Cron-3DMotorKur.cmd" call "%~dp0Cron-3DMotorKur.cmd" "%TARGET%"

echo.
echo  ========================================================
echo   [BASARILI] CRON KALICI OLARAK KURULDU!
echo  ========================================================
echo   Oyunu normal sekilde baslat (play.cmd / series-s.cmd / series-x.cmd).
echo   Oyuna girdiginde sag ustte "Cron v1.2.2 hazir" bildirimi gorunur.
echo.
echo   Menuyu Ac / Kapat : F5   (Gamepad: RB + Sol Ok)
echo   Noclip (Ucma)     : F11
echo   Temiz Kayit Modu  : F8
echo   Kaldirmak icin    : Cron-Kaldir.cmd
echo.
pause
