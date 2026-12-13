@echo off
setlocal
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
gcc -mwindows -O2 -D_CRT_SECURE_NO_WARNINGS chrtool_chr.c chrtool_gen.c chrtool_ui.c ^
  -lgdi32 -lmsimg32 -lcomdlg32 -o ..\..\bin\chrtool.exe || exit /b 1
echo OK: tools\bin\chrtool.exe
exit /b 0
