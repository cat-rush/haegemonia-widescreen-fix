@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0Setup.ps1" Uninstall "%~1"
set "result=%errorlevel%"
pause
exit /b %result%
