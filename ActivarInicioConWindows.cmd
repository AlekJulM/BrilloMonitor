@echo off
setlocal
call "%~dp0SeleccionarBrillo.cmd" || exit /b 2
cscript.exe //nologo "%~dp0IniciarBrilloHotkeys.vbs" /instalar || exit /b 1
start "" "%BRILLO_EXE%"
echo Inicio activado para %BRILLO_CPU%.

