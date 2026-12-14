@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
set "stage=.hook-build"
mkdir "%stage%" || goto fail
gcc -O2 compile_cloud.c -ld3dcompiler_47 -o "%stage%\compile_cloud.exe" || goto failedbuild
"%stage%\compile_cloud.exe" > "%stage%\cloud_shader.h" || goto failedbuild
gcc -m32 -shared -O2 -I"%stage%" hghook.c cloud9.c proxy.def -o "%stage%\binkw32.dll"
if errorlevel 1 goto failedbuild
if /i "%~1"=="check" (
    del "%stage%\binkw32.dll" || goto fail
    echo Compile and link OK.
) else (
    move /Y "%stage%\binkw32.dll" "binkw32.dll" >nul || goto fail
    echo Built %~nx0 output: binkw32.dll
)
del "%stage%\compile_cloud.exe" "%stage%\cloud_shader.h"
rmdir "%stage%" || goto fail
popd
exit /b 0
:failedbuild
for %%F in (binkw32.dll compile_cloud.exe cloud_shader.h) do if exist "%stage%\%%F" del "%stage%\%%F"
rmdir "%stage%"
:fail
popd
exit /b 1
