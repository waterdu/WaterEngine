@echo off
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0AnimationWorkbench.ps1" %*
exit /b %errorlevel%
