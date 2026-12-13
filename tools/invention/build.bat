@echo off
setlocal
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
gcc -mwindows -O2 -D_CRT_SECURE_NO_WARNINGS ttcore.c invdata.c InvEditor.c ^
  -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lole32 -o ..\..\bin\InventionEditor.exe || exit /b 1
echo OK: tools\bin\InventionEditor.exe
exit /b 0
