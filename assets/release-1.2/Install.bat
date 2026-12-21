@echo off
setlocal
powershell.exe -NoProfile -File "%~dp0Setup.ps1" -Action Install %*
set "result=%errorlevel%"
pause
exit /b %result%
