@echo off
setlocal
cd /d "%~dp0" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
set "PROBE=%TEMP%\invention-test-%RANDOM%-%RANDOM%"
g++ -Wall -Wextra -std=c++17 -municode -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -I..\src catalog_test.cpp ..\src\catalog.cpp ..\src\game_text.cpp ..\src\tech_tree.cpp -o "%PROBE%.exe" -static || exit /b 1
"%PROBE%.exe" "%~1" "%PROBE%"
set "RESULT=%ERRORLEVEL%"
del "%PROBE%.exe"
exit /b %RESULT%
