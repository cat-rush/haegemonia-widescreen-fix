@echo off
setlocal
for %%T in (inf map script font invention) do (
    call "%~dp0%%T\build.bat" || exit /b 1
)
exit /b 0
