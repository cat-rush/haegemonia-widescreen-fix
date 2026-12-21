@echo off
setlocal
powershell.exe -NoProfile -File "%~dp0Setup.ps1" -Action Restore %*
set "result=%errorlevel%"
pause
exit /b %result%
