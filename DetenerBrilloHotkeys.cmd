@echo off
setlocal
call "%~dp0SeleccionarBrillo.cmd" || exit /b 2
"%BRILLO_EXE%" -Stop
exit /b %errorlevel%

