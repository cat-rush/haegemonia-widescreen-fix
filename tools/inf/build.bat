@echo off
setlocal
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
gcc -O2 -municode inftool.c -o ..\..\bin\inftool.exe || exit /b 1
echo OK: tools\bin\inftool.exe
exit /b 0
