@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Zig 0.15.2 portable aporta Clang, LLD, cabeceras e import libraries de Win32.
rem ZIG_EXE permite elegir zig.exe. BRILLO_OUT cambia el directorio de salida.
rem Sin argumentos compila las tres arquitecturas. Tambien admite x64, x86 y arm64.
pushd "%~dp0" || exit /b 1
if not defined ZIG_EXE for %%I in (zig.exe) do set "ZIG_EXE=%%~$PATH:I"
if not defined ZIG_EXE set "ZIG_EXE=%USERPROFILE%\Tools\BrilloMonitorBuild\zig-x86_64-windows-0.15.2\zig.exe"
if not exist "%ZIG_EXE%" (
  echo Se requiere Zig portable 0.15.2 para recompilar. Consulte LEEME.txt.
  exit /b 1
)
for %%I in ("%ZIG_EXE%") do set "ZIG_LIB=%%~dpIlib"
if not defined BRILLO_OUT set "BRILLO_OUT=%~dp0"
if not exist "%BRILLO_OUT%\." mkdir "%BRILLO_OUT%" || exit /b 1
:tempdir
set "BUILD_TMP=%TEMP%\BrilloBuild-%RANDOM%-%RANDOM%"
mkdir "%BUILD_TMP%" 2>nul && goto tempready
if exist "%BUILD_TMP%\." goto tempdir
exit /b 1
:tempready
set "FAILED=0"
if "%~1"=="" goto all
call :build "%~1"
goto finish
:all
for %%A in (x64 x86 arm64) do call :build %%A
:finish
rem Todos los archivos temporales de esta compilacion viven en BUILD_TMP.
for %%F in ("%BUILD_TMP%\*.exe" "%BUILD_TMP%\*.lib" "%BUILD_TMP%\*.o" "%BUILD_TMP%\*.def" "%BUILD_TMP%\*.res" "%BUILD_TMP%\*.pdb") do if exist "%%~fF" del /q "%%~fF"
rmdir "%BUILD_TMP%"
popd
exit /b %FAILED%

:build
if "%FAILED%"=="1" exit /b 1
set "ARCH=%~1"
set "TARGET="
if /i "%ARCH%"=="x64"   (set "TARGET=x86_64-windows-gnu"& set "DLLM=i386:x86-64")
if /i "%ARCH%"=="x86"   (set "TARGET=x86-windows-gnu"& set "DLLM=i386")
if /i "%ARCH%"=="arm64" (set "TARGET=aarch64-windows-gnu"& set "DLLM=arm64")
if not defined TARGET (
  echo Arquitectura desconocida. Use x64, x86 o arm64.
  set "FAILED=1"
  exit /b 1
)
set "NAME=BrilloMonitorHotkeys_%ARCH%.exe"
if /i "%ARCH%"=="x64" set "NAME=BrilloMonitorHotkeys.exe"
rem Compila cada unidad C. Las conversiones de GetProcAddress usan su prototipo Win32.
for %%S in (BrilloMonitorHotkeys.c src\sistema.c src\motor.c src\monitor.c src\panel.c src\osd.c src\memoria.c) do (
  "%ZIG_EXE%" cc -target %TARGET% -std=gnu11 -Os -g0 -ffreestanding -fno-builtin -fno-sanitize=all -fstack-protector-strong -ffunction-sections -fdata-sections -Wall -Wextra -Wno-cast-function-type-mismatch -c "%%S" -o "%BUILD_TMP%\%%~nS.o" || goto fail
)
rem Las .lib solo describen las exportaciones del sistema segun MinGW-w64.
for %%L in (kernel32 user32 gdi32) do call :imports %%L || goto fail
set "RT="
if /i "%ARCH%"=="x86" (
  rem Solo i686 necesita las operaciones auxiliares de division 64/64.
  "%ZIG_EXE%" cc -target %TARGET% -Os -ffreestanding -fno-builtin -fno-sanitize=all -c src\division_x86.c -o "%BUILD_TMP%\division_x86.o" || goto fail
  set "RT=division_x86.o"
)
"%ZIG_EXE%" rc /I src /fo "%BUILD_TMP%\manifest.res" src\manifest.rc || goto fail
pushd "%BUILD_TMP%" || goto fail
"%ZIG_EXE%" lld-link /nologo /nodefaultlib /subsystem:windows,10.0 /machine:%ARCH% /entry:entry /stack:262144,4096 /opt:ref,icf /dynamicbase /nxcompat /timestamp:0 /out:%NAME% BrilloMonitorHotkeys.o sistema.o motor.o monitor.o panel.o osd.o memoria.o manifest.res kernel32.lib user32.lib gdi32.lib %RT%
set "LINK_RC=%errorlevel%"
popd
if not "%LINK_RC%"=="0" goto fail
if errorlevel 1 goto fail
copy /y "%BUILD_TMP%\%NAME%" "%BRILLO_OUT%\%NAME%" >nul || goto fail
echo Compilado %NAME% ^(%TARGET%^)
exit /b 0
:fail
set "FAILED=1"
exit /b 1

:imports
set "DEFS=%ZIG_LIB%\libc\mingw"
set "DEF=%DEFS%\lib-common\%~1.def"
if /i "%ARCH%"=="x86" (
  "%ZIG_EXE%" dlltool -k -m %DLLM% -d "%DEFS%\lib32\%~1.def" -l "%BUILD_TMP%\%~1.lib"
  exit /b
)
if exist "%DEF%" goto makelib
set "DEF=%BUILD_TMP%\%~1.def"
"%ZIG_EXE%" cc -target %TARGET% -E -P -x c -I "%DEFS%\def-include" "%DEFS%\lib-common\%~1.def.in" -o "%DEF%" || exit /b 1
:makelib
"%ZIG_EXE%" dlltool -m %DLLM% -d "%DEF%" -l "%BUILD_TMP%\%~1.lib"
exit /b
