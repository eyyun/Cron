@echo off
chcp 65001 >nul
setlocal EnableExtensions
title Cron v1.2.2 - Opsiyonel Gelismis 3D Motor Kurulumu (larp ve Gimzzy V4.0.4)
cd /d "%~dp0"

set "STD_URL=https://github.com/eyyun/larp/releases/download/avatar3d-v1.2.1/larp.exe"
set "STD_SHA256=F25DA574E8DB7F3DFCF81419FB89A2B896E03C6075E87E98201DE07883C33ACD"

set "GIMZZY_URL=https://github.com/eyyun/larp/releases/download/gimzzy-v4.0.4-avatar3d/larp.exe"
set "GIMZZY_SHA256=3433D4DB6A60B2D6511DAFB9F0A381CEEC547F11864CF1036DD04BB825991AC9"

echo.
echo  ========================================================
echo   CRON v1.2.2 - Opsiyonel Gelismis 3D Motor Kurulumu
echo  ========================================================
echo.
echo   Bilgi: Cron v1.2.2 icindeki Evrensel D3D12 motoru sayesinde
echo   modifiyesiz larp / Gimzzy / VIctory / darner'da zaten 3D calisir!
echo   Bu arac istege bagli olarak gercek duvar derinlik gizlemesi
echo   ve HDR gokyuzu isiklandirmali Katman 1 larp.exe yukler:
echo   https://github.com/eyyun/larp/releases
echo.

set "TARGET=%~1"
if defined TARGET set "TARGET=%TARGET:"=%"
if not defined TARGET if exist "%~dp0bin\larp.exe" set "TARGET=%~dp0"
if not defined TARGET if exist "X:\larp\bin\larp.exe" set "TARGET=X:\larp"

if defined TARGET (
    if "%TARGET:~-1%"=="\" set "TARGET=%TARGET:~0,-1%"
    if "%~1"=="" (
        echo  larp klasoru bulundu: %TARGET%
        set /p "ANS= Bu klasordeki larp.exe icin devam edilsin mi? (E/h, Enter=Evet): "
        if /i "%ANS%"=="h" set "TARGET="
    )
)

:ask_dir
if not defined TARGET (
    set /p "TARGET= larp veya Gimzzy klasorunun tam yolunu yaz (ornek: C:\larp): "
)
set "TARGET=%TARGET:"=%"
if "%TARGET:~-1%"=="\" set "TARGET=%TARGET:~0,-1%"

if not exist "%TARGET%\bin\larp.exe" (
    echo  [UYARI] "%TARGET%\bin\larp.exe" bulunamadi! Dogru klasoru secin.
    set "TARGET="
    goto ask_dir
)

set "EXE=%TARGET%\bin\larp.exe"
set "ORIG=%TARGET%\bin\larp.exe.cron-orig"

powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes('%EXE%'); $m=[Text.Encoding]::ASCII.GetBytes('LarpAvatar3D_v1'); $ok=$false; for($i=0;$i -le $b.Length-$m.Length;$i++){ if($b[$i] -eq $m[0]){ $match=$true; for($j=1;$j -lt $m.Length;$j++){ if($b[$i+$j] -ne $m[$j]){ $match=$false; break } }; if($match){ $ok=$true; break } } }; if($ok){ exit 0 } else { exit 1 }"
if not errorlevel 1 (
    echo.
    echo  [OK] "%EXE%" zaten Gelismis Katman 1 3D motorunu iceriyor!
    if not exist "%ORIG%" goto already_ok
    goto ask_restore
)
goto detect_variant

:already_ok
if "%~1"=="" pause
exit /b 0

:ask_restore
echo.
set /p "RESTORE= Orijinal yedek [larp.exe.cron-orig] geri yuklensin mi? [e/H, Enter=Hayir]: "
if /i "%RESTORE%"=="e" goto do_restore
if "%~1"=="" pause
exit /b 0

:detect_variant
powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes('%EXE%'); $m=[Text.Encoding]::ASCII.GetBytes('GIMZZY'); $ok=$false; for($i=0;$i -le $b.Length-$m.Length;$i++){ if($b[$i] -eq $m[0]){ $match=$true; for($j=1;$j -lt $m.Length;$j++){ if($b[$i+$j] -ne $m[$j]){ $match=$false; break } }; if($match){ $ok=$true; break } } }; if($ok){ exit 0 } else { exit 1 }"
if not errorlevel 1 (
    set "VARIANT=Gimzzy V4.0.4"
    set "LARP_URL=%GIMZZY_URL%"
    set "LARP_SHA256=%GIMZZY_SHA256%"
) else (
    set "VARIANT=Standart larp"
    set "LARP_URL=%STD_URL%"
    set "LARP_SHA256=%STD_SHA256%"
)

echo.
echo  Algilanan surum: %VARIANT%
set /p "GO= %VARIANT% icin Katman 1 [Derinlik + HDR] larp.exe indirilsin mi? [E/h, Enter=Evet]: "
if /i "%GO%"=="h" (
    echo  Atlandi. Cron dahili Evrensel D3D12 motoru ile 3D calismaya devam edecektir.
    if "%~1"=="" pause
    exit /b 0
)

powershell -NoProfile -Command "if (Get-Process -Name larp -ErrorAction SilentlyContinue) { exit 1 } else { exit 0 }"
if errorlevel 1 (
    echo.
    echo  [UYARI] larp.exe su anda acik! larp.exe degisimi icin once oyunu kapatin.
    if "%~1"=="" pause
    exit /b 1
)

echo.
echo  Indiriliyor: %LARP_URL%
set "DL=%EXE%.cron-dl"
if exist "%DL%" del /f /q "%DL%"

powershell -NoProfile -Command "$ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -UseBasicParsing -Uri '%LARP_URL%' -OutFile '%DL%'; $h=(Get-FileHash -Algorithm SHA256 '%DL%').Hash.ToUpper(); if ($h -ne '%LARP_SHA256%') { Write-Error ('SHA256 eslesmedi: ' + $h); Remove-Item -Force '%DL%' -ErrorAction SilentlyContinue; exit 2 }"
if errorlevel 1 (
    echo.
    echo  [HATA] Indirme veya SHA-256 dogrulamasi basarisiz oldu! Orijinal larp.exe degistirilmedi.
    if exist "%DL%" del /f /q "%DL%"
    if "%~1"=="" pause
    exit /b 1
)

if not exist "%ORIG%" (
    copy /y "%EXE%" "%ORIG%" >nul
    echo  [+] Orijinal larp.exe yedeklendi: bin\larp.exe.cron-orig
)

move /y "%DL%" "%EXE%" >nul
if errorlevel 1 (
    echo  [HATA] "%EXE%" uzerine yazilamadi!
    if "%~1"=="" pause
    exit /b 1
)

echo.
echo  ========================================================
echo   [BASARILI] %VARIANT% Katman 1 3D MOTOR KURULDU!
echo  ========================================================
if "%~1"=="" pause
exit /b 0

:do_restore
powershell -NoProfile -Command "if (Get-Process -Name larp -ErrorAction SilentlyContinue) { exit 1 } else { exit 0 }"
if errorlevel 1 (
    echo  [UYARI] larp.exe acikken geri yuklenemez! Once oyunu kapatin.
    if "%~1"=="" pause
    exit /b 1
)
copy /y "%ORIG%" "%EXE%" >nul && echo  [TAMAM] Orijinal larp.exe geri yuklendi.
if "%~1"=="" pause
exit /b 0
