@echo off
setlocal
call "%~dp0SeleccionarBrillo.cmd" || exit /b 2
"%BRILLO_EXE%" -Status
set "RC=%errorlevel%"
if /i not "%~1"=="/nopause" pause
exit /b %RC%

