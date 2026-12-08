@echo off
chcp 65001 >nul
setlocal EnableExtensions
title Cron v1.2.1 - Recep Ivedik ve Fiat 126 Bis 3D Motor Kurulumu
cd /d "%~dp0"

set "LARP_URL=https://github.com/eyyun/larp/releases/download/avatar3d-v1.2.1/larp.exe"
set "LARP_SHA256=F25DA574E8DB7F3DFCF81419FB89A2B896E03C6075E87E98201DE07883C33ACD"

echo.
echo  ========================================================
echo   CRON v1.2.1 - 3D Motor Kurulumu (Recep ve Fiat 126 Bis)
echo  ========================================================
echo.
echo   Acik kaynak GPL-3.0: https://github.com/eyyun/larp/releases/tag/avatar3d-v1.2.1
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
    set /p "TARGET= larp klasorunun tam yolunu yaz (ornek: C:\larp veya X:\larp): "
)
set "TARGET=%TARGET:"=%"
if "%TARGET:~-1%"=="\" set "TARGET=%TARGET:~0,-1%"

if not exist "%TARGET%\bin\larp.exe" (
    echo  [UYARI] "%TARGET%\bin\larp.exe" bulunamadi! Dogru larp klasorunu secin.
    set "TARGET="
    goto ask_dir
)

set "EXE=%TARGET%\bin\larp.exe"
set "ORIG=%TARGET%\bin\larp.exe.cron-orig"

powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes('%EXE%'); $m=[Text.Encoding]::ASCII.GetBytes('LarpAvatar3D_v1'); $ok=$false; for($i=0;$i -le $b.Length-$m.Length;$i++){ if($b[$i] -eq $m[0]){ $match=$true; for($j=1;$j -lt $m.Length;$j++){ if($b[$i+$j] -ne $m[$j]){ $match=$false; break } }; if($match){ $ok=$true; break } } }; if($ok){ exit 0 } else { exit 1 }"
if not errorlevel 1 (
    echo.
    echo  [OK] "%EXE%" zaten 3D Recep Ivedik ve Fiat 126 Bis motoru ile uyumlu!
    if not exist "%ORIG%" goto already_ok
    goto ask_restore
)
goto need_install

:already_ok
if "%~1"=="" pause
exit /b 0

:ask_restore
echo.
set /p "RESTORE= Orijinal yedek [larp.exe.cron-orig] geri yuklensin mi? [e/H, Enter=Hayir]: "
if /i "%RESTORE%"=="e" goto do_restore
if "%~1"=="" pause
exit /b 0

:need_install

echo.
echo  Mevcut larp.exe 3D Avatar koprusunu icermiyor ^(varsayilan larp^).
set /p "GO= 3D motorlu larp.exe otomatik indirilip yedekli kurulsun mu? [E/h, Enter=Evet]: "
if /i "%GO%"=="h" (
    echo  Iptal edildi. Not: 3D motor olmadan Cron Jason/araci gizlemeden calismaya devam eder.
    if "%~1"=="" pause
    exit /b 0
)

powershell -NoProfile -Command "if (Get-Process -Name larp -ErrorAction SilentlyContinue) { exit 1 } else { exit 0 }"
if errorlevel 1 (
    echo.
    echo  [UYARI] larp.exe su anda acik! larp.exe degisimi icin once oyunu kapatin.
    echo  Oyunu kapattiktan sonra Cron-3DMotorKur.cmd dosyasini tekrar calistirin.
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
    echo  [HATA] "%EXE%" uzerine yazilamadi! Yonetici olarak veya oyun kapaliyken deneyin.
    if "%~1"=="" pause
    exit /b 1
)

echo.
echo  ========================================================
echo   [BASARILI] 3D MOTOR KURULDU!
echo  ========================================================
echo   Artik oyunu baslatip Recep Ivedik ve Fiat 126 Bis modunu
echo   birebir 3D motor ici isiklandirma ve golgelerle oynayabilirsin!
echo   ^(Kaldirmak icin Cron-Kaldir.cmd veya Cron-3DMotorKur.cmd kullan.^)
echo.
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
