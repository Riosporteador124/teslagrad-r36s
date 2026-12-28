@echo off
chcp 65001 >nul
title PREPARADOR DANI
"%~dp0_preparador\python.exe" -I -B -X utf8 "%~dp0preparar.py" --root "%~dp0." %*
set "DANI_PREP_EXIT=%errorlevel%"
if not "%DANI_PREP_EXIT%"=="0" echo Revisa el mensaje anterior. No abras el port hasta completar la preparacion.
pause
exit /b %DANI_PREP_EXIT%
