@echo off
rem Extracts the BB-PURE region of the shipped bb_profile.cc and compiles it stand-alone (MSVC), then runs determinism /
rem uniformity / avalanche checks. Needs only Visual Studio's vcvars64.bat (path below) - no Chromium tree.
setlocal
set "ENGINE=%~dp0..\.."
set "WORK=%TEMP%\bb-hash-test"
if not exist "%WORK%\third_party\blink\public\common\bb" mkdir "%WORK%\third_party\blink\public\common\bb"
copy /y "%ENGINE%\files\third_party\blink\public\common\bb\bb_profile.h" "%WORK%\third_party\blink\public\common\bb\" >nul
> "%WORK%\third_party\blink\public\common\common_export.h" echo #define BLINK_COMMON_EXPORT
powershell -NoProfile -Command "$t=Get-Content -Raw '%ENGINE%\files\third_party\blink\common\bb\bb_profile.cc'; $m=[regex]::Match($t,'(?s)// BB-PURE-BEGIN.*?// BB-PURE-END'); Set-Content -Encoding ascii '%WORK%\pure.inc' $m.Value"
copy /y "%~dp0hash_harness.cc" "%WORK%\harness.cc" >nul
call "C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%WORK%"
cl /nologo /std:c++20 /EHsc /W4 /WX /I. harness.cc /Fe:harness.exe || exit /b 1
.\harness.exe
