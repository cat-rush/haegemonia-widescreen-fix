@echo off
setlocal DisableDelayedExpansion
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
windres app.rc -O coff -o ..\..\bin\invention.res || exit /b 1
g++ -O2 -std=c++17 -Wall -Wextra -municode -mwindows -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX ^
  editor.cpp catalog.cpp game_text.cpp tech_tree.cpp ..\..\bin\invention.res -o ..\..\bin\inventioneditor.exe ^
  -static -lcomctl32 -lgdi32 -luser32 -lshell32 -lole32 -luuid || exit /b 1
del ..\..\bin\invention.res
echo OK: tools\bin\inventioneditor.exe
if /i "%~1"=="local" exit /b 0
if not exist "..\deploy.local.txt" exit /b 0
set "GAME_DIR="
for /f "usebackq delims=" %%D in ("..\deploy.local.txt") do if not defined GAME_DIR set "GAME_DIR=%%D"
if not defined GAME_DIR (echo Empty tools\invention\deploy.local.txt 1>&2 & exit /b 1)
if not exist "%GAME_DIR%\Game.exe" (echo Missing Game.exe in "%GAME_DIR%" 1>&2 & exit /b 1)
if not exist "%GAME_DIR%\Game_Inf\Inventions\." (echo Missing Inventions in "%GAME_DIR%" 1>&2 & exit /b 1)
set "SOURCE=..\..\bin\inventioneditor.exe"
set "TARGET=%GAME_DIR%\inventioneditor.exe"
if exist "%TARGET%\*" (echo Invalid editor path: "%TARGET%" 1>&2 & exit /b 1)
if exist "%TARGET%" (
    fc.exe /b "%SOURCE%" "%TARGET%" >nul
    if not errorlevel 1 (
        echo Already installed: "%TARGET%"
        exit /b 0
    )
)
set "STAGED=%GAME_DIR%\inventioneditor-%RANDOM%-%RANDOM%.tmp"
if exist "%STAGED%" exit /b 1
copy /b /y "%SOURCE%" "%STAGED%" >nul && fc.exe /b "%SOURCE%" "%STAGED%" >nul && move /y "%STAGED%" "%TARGET%" >nul && fc.exe /b "%SOURCE%" "%TARGET%" >nul
if errorlevel 1 (
    if exist "%STAGED%" del "%STAGED%"
    echo Could not install inventioneditor.exe. Close the editor and check folder permissions. 1>&2
    exit /b 1
)
echo Installed and verified: "%TARGET%"
exit /b 0
