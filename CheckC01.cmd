@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\check_c01_export.ps1" %*
exit /b %ERRORLEVEL%
