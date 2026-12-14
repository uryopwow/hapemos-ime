@echo off
rem ============================================================
rem  Hapemos voice IME — TIP registration helper (one command)
rem  DR: docs/dr/voice-ipc-zero-config.md
rem
rem  Registers the built hapemos-ime TIP DLLs (mozc_tip64.dll /
rem  mozc_tip32.dll) via regsvr32. Run as Administrator.
rem
rem  Usage:
rem    setup_voice_ime.bat            register
rem    setup_voice_ime.bat /unreg   unregister
rem ============================================================
setlocal

net session >nul 2>&1
if errorlevel 1 (
  echo [setup_voice_ime] Administrator rights are required.
  echo Right-click this file and choose "Run as administrator".
  exit /b 1
)

set "ROOT=%~dp0.."
set "DLL64=%ROOT%\src\bazel-bin\win32\tip\mozc_tip64.dll"
set "DLL32=%ROOT%\src\bazel-bin\win32\tip\mozc_tip32.dll"

if /i "%~1"=="/unreg" goto :unreg

if not exist "%DLL64%" (
  echo [setup_voice_ime] %DLL64% not found.
  echo Build first: cd src ^&^& bazelisk build --config oss_windows -c opt //win32/tip:mozc_tip64
  exit /b 1
)

regsvr32 /s "%DLL64%"
if errorlevel 1 ( echo [setup_voice_ime] regsvr32 64bit failed & exit /b 1 )
echo [setup_voice_ime] registered %DLL64%

if exist "%DLL32%" (
  regsvr32 /s "%DLL32%"
  if not errorlevel 1 echo [setup_voice_ime] registered %DLL32%
)

echo.
echo Done. The voice connector is enabled by default.
echo Set HAPEMOS_VOICE_INPUT=0 ^(system env^) and restart apps to disable.
echo Then launch:  I:\Programming\Hapemos\run-voice-ime.bat
exit /b 0

:unreg
if exist "%DLL64%" ( regsvr32 /u /s "%DLL64%" && echo [setup_voice_ime] unregistered %DLL64% )
if exist "%DLL32%" ( regsvr32 /u /s "%DLL32%" && echo [setup_voice_ime] unregistered %DLL32% )
exit /b 0
