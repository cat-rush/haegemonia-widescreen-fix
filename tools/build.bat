@echo off
setlocal
for %%T in (inf map script invention font) do (
    call "%~dp0%%T\build.bat" || exit /b 1
)
exit /b 0
