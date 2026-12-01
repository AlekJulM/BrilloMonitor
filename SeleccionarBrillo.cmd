@echo off
rem Devuelve BRILLO_EXE al .cmd que hace CALL. WOW64 anuncia la CPU nativa por separado.
set "BRILLO_CPU=%PROCESSOR_ARCHITECTURE%"
if defined PROCESSOR_ARCHITEW6432 set "BRILLO_CPU=%PROCESSOR_ARCHITEW6432%"
set "BRILLO_EXE="
if /i "%BRILLO_CPU%"=="AMD64" set "BRILLO_EXE=%~dp0BrilloMonitorHotkeys.exe"
if /i "%BRILLO_CPU%"=="ARM64" set "BRILLO_EXE=%~dp0BrilloMonitorHotkeys_arm64.exe"
if /i "%BRILLO_CPU%"=="x86"   set "BRILLO_EXE=%~dp0BrilloMonitorHotkeys_x86.exe"
if not defined BRILLO_EXE exit /b 2
if not exist "%BRILLO_EXE%" exit /b 2
exit /b 0
