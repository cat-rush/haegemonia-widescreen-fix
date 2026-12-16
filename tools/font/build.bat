@echo off
setlocal DisableDelayedExpansion
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
windres app.rc -O coff -o ..\..\bin\font.res || exit /b 1
gcc -mwindows -O2 -D_CRT_SECURE_NO_WARNINGS chrtool_chr.c chrtool_gen.c chrtool_ui.c ..\..\bin\font.res ^
  -lgdi32 -lmsimg32 -lcomdlg32 -lcomctl32 -o ..\..\bin\chrtool.exe || exit /b 1
del ..\..\bin\font.res
echo OK: tools\bin\chrtool.exe
if /i "%~1"=="local" exit /b 0
if not exist "..\deploy.local.txt" exit /b 0
set "GAME_DIR="
for /f "usebackq delims=" %%D in ("..\deploy.local.txt") do if not defined GAME_DIR set "GAME_DIR=%%D"
if not defined GAME_DIR (echo Empty tools\font\deploy.local.txt 1>&2 & exit /b 1)
if not exist "%GAME_DIR%\Game.exe" (echo Missing Game.exe in "%GAME_DIR%" 1>&2 & exit /b 1)
if not exist "%GAME_DIR%\GFX\Font\." (echo Missing fonts in "%GAME_DIR%" 1>&2 & exit /b 1)
set "SOURCE=..\..\bin\chrtool.exe"
set "TARGET=%GAME_DIR%\chrtool.exe"
if exist "%TARGET%\*" (echo Invalid editor path: "%TARGET%" 1>&2 & exit /b 1)
set "STAGED=%GAME_DIR%\chrtool-%RANDOM%-%RANDOM%.tmp"
if exist "%STAGED%" exit /b 1
copy /b /y "%SOURCE%" "%STAGED%" >nul && fc.exe /b "%SOURCE%" "%STAGED%" >nul && move /y "%STAGED%" "%TARGET%" >nul && fc.exe /b "%SOURCE%" "%TARGET%" >nul
if errorlevel 1 (
    if exist "%STAGED%" del "%STAGED%"
    echo Could not install chrtool.exe. Close the font editor and check folder permissions. 1>&2
    exit /b 1
)
echo Installed and verified: "%TARGET%"
exit /b 0
