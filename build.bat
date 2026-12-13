@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
set "stage=.hook-build"
mkdir "%stage%" || goto fail
gcc -m32 -shared -O2 hghook.c proxy.def -o "%stage%\binkw32.dll"
if errorlevel 1 goto failedbuild
if /i "%~1"=="check" (
    del "%stage%\binkw32.dll" || goto fail
    echo Compile and link OK.
) else (
    move /Y "%stage%\binkw32.dll" "binkw32.dll" >nul || goto fail
    echo Built %~nx0 output: binkw32.dll
)
rmdir "%stage%" || goto fail
popd
exit /b 0
:failedbuild
if exist "%stage%\binkw32.dll" del "%stage%\binkw32.dll"
rmdir "%stage%"
:fail
popd
exit /b 1
