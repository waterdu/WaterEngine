@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\check_q01.ps1" %*
exit /b %ERRORLEVEL%
