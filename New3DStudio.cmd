@echo off
setlocal DisableDelayedExpansion
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\new_3d_studio.ps1" %*
exit /b %errorlevel%
