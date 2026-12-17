@echo off
setlocal DisableDelayedExpansion
cd /d "%~dp0src" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
if not exist ..\..\bin\ mkdir ..\..\bin || exit /b 1
windres app.rc -O coff -o ..\..\bin\map.res || exit /b 1
g++ -O2 -std=c++17 -municode -mwindows -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN ^
  main.cpp gui.cpp model.cpp validate.cpp ..\..\script\src\inflate.cpp ..\..\bin\map.res ^
  -o ..\..\bin\mapeditor.exe ^
  -static -lcomctl32 -lcomdlg32 -lgdi32 -lgdiplus -lole32 -luser32 -lkernel32 -lshell32 || exit /b 1
del ..\..\bin\map.res
echo OK: tools\bin\mapeditor.exe
if /i "%~1"=="local" exit /b 0
if not exist "..\deploy.local.txt" exit /b 0
set "GAME_DIR="
set /p "GAME_DIR=" < "..\deploy.local.txt"
if not defined GAME_DIR goto bad_target
if not exist "%GAME_DIR%\Game.exe" goto bad_target
if not exist "%GAME_DIR%\Game_Inf\Levels\." goto bad_target
if exist "%GAME_DIR%\mapeditor.exe" (
    fc.exe /b "..\..\bin\mapeditor.exe" "%GAME_DIR%\mapeditor.exe" >nul
    if not errorlevel 1 (
        echo Already installed: "%GAME_DIR%\mapeditor.exe"
        exit /b 0
    )
)
set "STAGED=%GAME_DIR%\mapeditor-%RANDOM%-%RANDOM%.tmp"
copy /b /y "..\..\bin\mapeditor.exe" "%STAGED%" >nul || goto failed
fc.exe /b "..\..\bin\mapeditor.exe" "%STAGED%" >nul || goto failed
move /y "%STAGED%" "%GAME_DIR%\mapeditor.exe" >nul || goto failed
echo Installed: "%GAME_DIR%\mapeditor.exe"
exit /b 0

:bad_target
echo Invalid game directory in tools\map\deploy.local.txt 1>&2
exit /b 1

:failed
if exist "%STAGED%" del "%STAGED%"
echo Could not install mapeditor.exe. Close the editor and check folder permissions. 1>&2
exit /b 1
