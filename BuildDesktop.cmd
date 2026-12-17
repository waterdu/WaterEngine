@echo off
setlocal DisableDelayedExpansion
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\desktop_launcher.ps1" Build %*
exit /b %errorlevel%
