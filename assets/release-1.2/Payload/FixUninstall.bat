@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "bin=%SystemRoot%\System32"
pushd "%~dp0" || goto failed
echo Haegemonia: Legions of Iron - Remove Widescreen Fix 1.2
for %%D in (. GFX GFX\Textures GFX\Font Game_Inf Game_Inf\GameText FixBackup) do call :regular %%D || goto failed
dir /a:l /b /s FixBackup 2>nul | "%bin%\findstr.exe" . >nul && goto failed
if not exist FixBackup\Originals.txt goto failed
if not exist FixBackup\Installed.txt goto failed
if not exist FixBackup\Traces.txt goto failed
if not exist Game.exe if not exist Hgm.exe if not exist Hgm109.exe goto failed
"%bin%\tasklist.exe" /nh | "%bin%\findstr.exe" /i /b /c:"Game.exe " /c:"Hgm.exe " /c:"Hgm109.exe " >nul && goto failed

rem Check the original files and installed copies before moving anything.
rem Only these names are eligible. Never execute a command from the backup.
echo Checking FixBackup...
set "files="
set /a count=0, originals=3 >nul
for %%F in (hghook.ini proj_log.txt hghook-crash.log nxremaster.ini nxremaster.dll) do call :check %%F settings || goto failed
for %%F in (d3d9.dll d3d8to9.dll GFX\Textures\Star-Loop.dds FixUninstall.bat) do call :check %%F || goto failed
for %%F in (fontA fontB fontC FontCrd FontJob NagyFont) do (
    call :check GFX\Font\%%F.chr optional || goto failed
    for %%C in (1251 1252) do for %%P in (0 1) do call :check GFX\Font\Nx_%%F_%%C_%%P.tga optional || goto failed
)
for %%F in (English:E German:G Spanish:S French:F Hungarian:H Italian:I Polish:PL Russian:R Japan:J) do (
    for /f "tokens=1,2 delims=:" %%L in ("%%F") do (
        call :regular Game_Inf\GameText\%%L || goto failed
        call :check Game_Inf\GameText\%%L\GAMETEXT_PATCH_%%M.txt optional || goto failed
    )
)
call :check d3d8.dll || goto failed
for /f %%N in ('%bin%\find.exe /v /c "" ^<FixBackup\Originals.txt') do if not %%N==%count% goto failed
for /f %%N in ('dir /s /b /a:-d FixBackup ^| %bin%\find.exe /v /c ""') do if not %%N==%originals% goto failed

rem Keep existing traces and personal files. Only remove new Remaster logs.
for /f %%F in ('dir /b /a:-d npc-v182-*.log 2^>nul ^| %bin%\findstr.exe /r /x "npc-v182-[0-9-]*\.log npc-v182-[0-9-]*-part[0-9]*\.log"') do call :trace %%F

rem Set the installed files aside until all originals are back in place.
echo Restoring game files...
mkdir FixBackup\Removed || goto failed
set "moved="
for %%F in (%files%) do call :restore %%F || goto rollback
for %%F in (%files%) do if exist "FixBackup\Removed\%%~nxF" del /f "FixBackup\Removed\%%~nxF"
rd FixBackup\Removed
del FixBackup\Originals.txt FixBackup\Installed.txt FixBackup\Traces.txt
for /d %%D in (FixBackup\Game_Inf\GameText\*) do rd "%%D"
for %%D in (Game_Inf\GameText Game_Inf GFX\Font GFX\Textures GFX) do rd "FixBackup\%%D" 2>nul
rd FixBackup
echo Widescreen Fix removed. Your saves and screenshots are untouched.
pause
rem End the batch before deleting it so cmd does not try to reopen it.
(goto) 2>nul & del "%~f0"

:check
if "%2"=="optional" (
    "%bin%\findstr.exe" /l /e /c:" %1" FixBackup\Originals.txt >nul || exit /b 0
)
call :hash FixBackup\%1 || exit /b 1
"%bin%\findstr.exe" /l /x /c:"%hash% %1" FixBackup\Originals.txt >nul || exit /b 1
set /a count+=1 >nul
if not "%hash%"=="-" set /a originals+=1 >nul
set "original=%hash%"
call :hash %1 || exit /b 1
if "%1"=="nxremaster.dll" call :remaster || exit /b 1
if not "%2"=="settings" (
    "%bin%\findstr.exe" /l /x /c:"%hash% %1" FixBackup\Installed.txt >nul || exit /b 1
)
if not "%1"=="FixUninstall.bat" set "files=%files% %1"
exit /b 0

:remaster
if "%hash%"=="-" exit /b 0
if "%hash%"=="%original%" exit /b 0
rem Only remove released Remaster builds (v16, v13, v8).
if /i "%hash%"=="5b377f19b56f01abd0a57613cce6dcd9af6b35050b9de3e516b3cacd33c66b49" exit /b 0
if /i "%hash%"=="740998c17d1d828da67c648675526d454eb5dd019f6cb3c5646c61518de411df" exit /b 0
if /i "%hash%"=="e522c65d66b340a7002ab242598358a85460dd458e3a8aded965da208e785bd9" exit /b 0
echo Move the unrecognized nxremaster.dll to your own backup first.
exit /b 1

:trace
call :regular %1 || exit /b 0
"%bin%\findstr.exe" /i /l /x /c:"%1" FixBackup\Traces.txt >nul && exit /b 0
"%bin%\findstr.exe" /b /c:"1 ms=" "%1" | "%bin%\findstr.exe" /c:" START empire=" /c:" SEGMENT empire=" >nul && set "files=%files% %1"
exit /b 0

:hash
set "hash=-"
call :regular %1 || exit /b 1
if not exist "%~1" exit /b 0
if exist "%~1\" exit /b 1
if "%~z1"=="0" (set "hash=empty" & exit /b 0)
for /f "skip=1" %%H in ('%bin%\certutil.exe -hashfile "%~1" SHA256') do (
    set "hash=%%H"
    goto hashDone
)
:hashDone
if "%hash:~63,1%"=="" exit /b 1
exit /b 0

:regular
set "attrs=%~a1-"
if not "%attrs:l=%"=="%attrs%" exit /b 1
exit /b 0

:restore
if exist "%1" move "%1" "FixBackup\Removed\%~nx1" >nul || exit /b 1
if exist "FixBackup\%1" move "FixBackup\%1" "%1" >nul || exit /b 1
set "moved=%1 %moved%"
exit /b 0

:rollback
for %%F in (%moved%) do if exist "%%F" move "%%F" "FixBackup\%%F" >nul || goto failed
for %%F in (%files%) do if exist "FixBackup\Removed\%%~nxF" move "FixBackup\Removed\%%~nxF" "%%F" >nul || goto failed
rd FixBackup\Removed
:failed
echo Uninstall stopped. Close the game and check FixBackup and the installed files.
pause
exit /b 1
