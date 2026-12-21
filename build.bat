@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "PATH=C:\w64devkit\bin;%PATH%"
set "stage=.hook-build"
mkdir "%stage%" || goto fail
gcc -O2 tools\compile_postfx.c -ld3dcompiler_47 -o "%stage%\compile_postfx.exe"
if errorlevel 1 goto failedbuild
"%stage%\compile_postfx.exe" > "%stage%\postfx_shaders.h"
if errorlevel 1 goto failedbuild
rem Link the SDK factory to the bundled renderer under its final, distinct name.
copy /b "vendor\d3d8to9\d3d8to9.dll" "%stage%\d3d8to9.dll" >nul || goto failedbuild
dlltool -m i386 --as-flags=--32 -k -d d3d8to9.def -l "%stage%\d3d8to9.a"
if errorlevel 1 goto failedbuild
gcc -m32 -shared -O2 -I"%stage%" hghook.c postfx9.c screenshot.c d3d8.def "%stage%\d3d8to9.a" -lgdiplus -lgdi32 -o "%stage%\d3d8.dll"
if errorlevel 1 goto failedbuild
if /i "%~1"=="check" (
    del "%stage%\d3d8.dll" "%stage%\d3d8to9.dll" || goto fail
    echo Fix core compiled and linked.
) else (
    move /Y "%stage%\d3d8to9.dll" "d3d8to9.dll" >nul || goto fail
    move /Y "%stage%\d3d8.dll" "d3d8.dll" >nul || goto fail
    echo Built Fix core: d3d8.dll with d3d8to9.dll
)
:cleanup
del "%stage%\postfx_shaders.h" "%stage%\compile_postfx.exe" "%stage%\d3d8to9.a"
rmdir "%stage%" || goto fail
popd
exit /b 0
:failedbuild
for %%F in (d3d8.dll d3d8to9.a d3d8to9.dll compile_postfx.exe postfx_shaders.h) do if exist "%stage%\%%F" del "%stage%\%%F"
rmdir "%stage%"
:fail
popd
exit /b 1
