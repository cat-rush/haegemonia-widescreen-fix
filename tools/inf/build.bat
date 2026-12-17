@echo off
setlocal DisableDelayedExpansion
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
gcc -O2 -Wall -Wextra -municode inftool.c -o ..\..\bin\inftool.exe || exit /b 1
echo OK: tools\bin\inftool.exe
if /i "%~1"=="local" exit /b 0
if not exist "..\deploy.local.txt" exit /b 0
set "GAME_DIR="
for /f "usebackq delims=" %%D in ("..\deploy.local.txt") do if not defined GAME_DIR set "GAME_DIR=%%D"
if not defined GAME_DIR (echo Empty tools\inf\deploy.local.txt 1>&2 & exit /b 1)
if not exist "%GAME_DIR%\Game.exe" (echo Missing Game.exe in "%GAME_DIR%" 1>&2 & exit /b 1)
if not exist "%GAME_DIR%\Game_Inf\." (echo Missing Game_Inf in "%GAME_DIR%" 1>&2 & exit /b 1)
set "SOURCE=..\..\bin\inftool.exe"
set "TARGET=%GAME_DIR%\inftool.exe"
if exist "%TARGET%\*" (echo Invalid converter path: "%TARGET%" 1>&2 & exit /b 1)
set "STAGED=%GAME_DIR%\inftool-%RANDOM%-%RANDOM%.tmp"
if exist "%STAGED%" exit /b 1
copy /b /y "%SOURCE%" "%STAGED%" >nul && fc.exe /b "%SOURCE%" "%STAGED%" >nul && move /y "%STAGED%" "%TARGET%" >nul && fc.exe /b "%SOURCE%" "%TARGET%" >nul
if errorlevel 1 (
    if exist "%STAGED%" del "%STAGED%"
    echo Could not install inftool.exe. Close the converter and check folder permissions. 1>&2
    exit /b 1
)
echo Installed and verified: "%TARGET%"
exit /b 0
