@echo off
setlocal
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
windres app.rc -O coff -o ..\..\bin\script.res || exit /b 1
g++ -O2 -std=c++17 -municode -mwindows -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN ^
  main.cpp gui.cpp model.cpp inflate.cpp catalog.cpp ..\..\bin\script.res ^
  -o ..\..\bin\scpeditor.exe ^
  -static -lcomctl32 -lcomdlg32 -lgdi32 -luser32 -lkernel32 -lshell32 -lole32 -luuid || exit /b 1
del ..\..\bin\script.res
echo OK: tools\bin\scpeditor.exe
exit /b 0
