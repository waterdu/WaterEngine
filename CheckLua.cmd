@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\check_lua.ps1" %*
exit /b %ERRORLEVEL%
