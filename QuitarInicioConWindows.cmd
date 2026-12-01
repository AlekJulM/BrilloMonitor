@echo off
setlocal
cscript.exe //nologo "%~dp0IniciarBrilloHotkeys.vbs" /quitar || exit /b 1
call "%~dp0DetenerBrilloHotkeys.cmd"
exit /b %errorlevel%

