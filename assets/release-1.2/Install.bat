@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "package=%~dp0"
set "bin=%SystemRoot%\System32"
echo Haegemonia: Legions of Iron - Widescreen Fix 1.2
echo Close the game and launcher before installing.
set "game="
if /i "%~1"=="-GameDir" set "game=%~2"
if not defined game set /p "game=Game folder (containing Game.exe or Hgm.exe): "
if not defined game goto failed
set "game=%game:"=%"

rem CertUtil is used only to compare local SHA-256 checksums.
pushd "%package%" || goto failed
echo Checking package files...
call :hash Files.sha256 || goto failed
if /i not "%hash%"=="1fd2a5ffdccbcd1e29e34d5fd50f4df50d3d0e12d0b21b119971d1c8403887db" goto failed
for /f "tokens=1,2" %%H in (Files.sha256) do call :verify %%I %%H || goto failed
pushd "%game%" || goto failed
echo Game folder: "%CD%"
if not exist Game.exe if not exist Hgm.exe if not exist Hgm109.exe goto failed
if not exist GFX\Textures\ goto failed
if not exist Game_Inf\ goto failed
if exist FixBackup goto previous
if exist FixUninstall.bat goto previous
if exist hggameplay.dll goto previous
for /d %%D in (Nx-Fix-1.*-Backup) do goto previous
for %%D in (. GFX GFX\Textures GFX\Font Game_Inf Game_Inf\GameText) do call :regular %%D || goto failed
"%bin%\tasklist.exe" /nh | "%bin%\findstr.exe" /i /b /c:"Game.exe " /c:"Hgm.exe " /c:"Hgm109.exe " >nul && goto failed
call :checkGame || goto failed

rem Save originals first. Nothing outside the selected folder is changed.
mkdir FixBackup || goto failed
set "changed="
mkdir FixBackup\GFX\Textures || goto rollback
set "settings=hghook.ini proj_log.txt hghook-crash.log nxremaster.ini nxremaster.dll"
for %%F in (%settings%) do call :save %%F keep || goto rollback
dir /b /a:-d npc-v182-*.log >FixBackup\Traces.txt 2>nul
echo Installing the graphics files...
call :put d3d9.dll || goto rollback
call :put d3d8.dll Payload\d3d8.dll || goto rollback
call :put d3d8to9.dll Payload\d3d8to9.dll || goto rollback
call :put GFX\Textures\Star-Loop.dds Payload\GFX\Textures\Star-Loop.dds || goto rollback
if not exist hghook.ini copy /b "%package%Payload\hghook.ini" hghook.ini >nul || goto rollback

rem Western fonts for Steam/GOG, Cyrillic for both Russian editions.
if defined fonts (
    echo Installing fonts from Fonts\%fonts%...
    mkdir FixBackup\GFX\Font || goto rollback
    for %%F in (fontA fontB fontC FontCrd FontJob NagyFont) do (
        call :font %%F.chr || goto rollback
        call :font Nx_%%F_%fonts%_0.tga || goto rollback
    )
    for %%F in (fontB FontCrd FontJob NagyFont) do call :font Nx_%%F_%fonts%_1.tga || goto rollback
)
if "%fonts%"=="1252" call :campaign || goto rollback
call :put FixUninstall.bat Payload\FixUninstall.bat || goto rollback
echo Installation complete. You can delete the extracted package.
echo Keep FixBackup and FixUninstall.bat in the game folder.
pause
exit /b 0

:campaign
rem Only patch installed languages. Leave gametexts.inf and mission scripts alone.
set "text=Game_Inf\GameText"
call :hash %text%\gametexts.inf || exit /b 1
if /i not "%hash%"=="e5f4a975d7e148f8de5cf16105b85d3123b3729e4d54904245deb8d270f3628b" (
    echo Non-standard or previously patched text list. Leaving campaign names alone.
    exit /b 0
)
for %%F in (English:E German:G Spanish:S French:F Hungarian:H Italian:I Polish:PL Russian:R Japan:J) do (
    for /f "tokens=1,2 delims=:" %%L in ("%%F") do (
        call :regular %text%\%%L || exit /b 1
        call :append %text%\%%L\GAMETEXT_PATCH_%%M.txt || exit /b 1
    )
)
exit /b 0

:append
if not exist "%~1" exit /b 0
rem Do not duplicate names or override a player's custom entries.
"%bin%\findstr.exe" /i /b /r /c:"\[JAPAN_94[1-9]\]" /c:"\[JAPAN_9[5-9][0-9]\]" /c:"\[JAPAN_10[0-4][0-9]\]" /c:"\[JAPAN_105[0-6]\]" "%~1" >nul
if errorlevel 2 exit /b 1
if not errorlevel 1 (
    echo Names already present. Skipping %~1
    exit /b 0
)
echo Adding campaign names to %~1
for %%D in ("FixBackup\%~1") do mkdir "%%~dpD" || exit /b 1
call :save %1 || exit /b 1
copy /b "FixBackup\%~1" "%~1" >nul || exit /b 1
rem Some tables (e.g. German) have no final line break.
echo.>>"%~1" || exit /b 1
type "%package%Payload\Game_Inf\GameText\MISSING.txt" >>"%~1" || exit /b 1
goto record

:font
call :put GFX\Font\%1 Fonts\%fonts%\%1
exit /b %errorlevel%

:put
call :save %1 || exit /b 1
if not "%~2"=="" copy /b "%package%%~2" "%~1" >nul || exit /b 1
:record
call :hash %1 || exit /b 1
(echo %hash% %~1)>>FixBackup\Installed.txt || exit /b 1
exit /b 0

:save
call :hash %1 || exit /b 1
if not "%hash%"=="-" (
    if "%~2"=="keep" (
        copy /b "%~1" "FixBackup\%~1" >nul || exit /b 1
        "%bin%\fc.exe" /b "%~1" "FixBackup\%~1" >nul || exit /b 1
    ) else (
        move "%~1" "FixBackup\%~1" >nul || exit /b 1
    )
)
set "changed=%~1 %changed%"
(echo %hash% %~1)>>FixBackup\Originals.txt || exit /b 1
exit /b 0

:checkGame
rem Only known old Fix loaders conflict. Other Bink versions are left alone.
call :hash binkw32.dll || exit /b 1
for %%H in (
    e3995cc7516db92c920fba0c5024a96d76fbe19a8a2169e9d9599bd18a79a2cc
    d7d9b755d8ab4c586ab0702c48330b4dcb3168aedbcd9bffe577b6ef8e82b85e
    ca314fe2be56a833043a77be59a119ed91513a7137345813f65049f97b911ddf
    b361caba9b1d1e89e02c35e17a10a8ac33c47a07f89b7dbfe8bbcc56b025560f
) do if /i "%hash%"=="%%H" (
    echo Remove the old Bink-based Fix first.
    exit /b 1
)

rem Back up stock dgVoodoo wrappers. Leave unrelated graphics mods to the player.
if exist d3d8.dll call :verify d3d8.dll efa7d296a9d9cd496c8a32f59fa1d844b32dabb20f252a09b74fc30231acecd5 || exit /b 1
if exist d3d9.dll call :verify d3d9.dll 54a8d4e0ba664e8d2067ed7e3d76b18215f5ef58eb278feeedfe00ec4167fc4d || exit /b 1
if exist d3d8to9.dll call :verify d3d8to9.dll 122928cfe225c25d30decf7184a5d37e490cecf3b58256ba3206c7e1853f8ab8 || exit /b 1
rem Identify the edition without requiring a particular EXE to install.
set "fonts="
call :hash Game.exe || exit /b 1
if /i "%hash%"=="54e0f8f7571e04e4793a4496e437c1d1e51066d98b0366ebda384c695843cd52" set "fonts=1252"
call :hash Hgm.exe || exit /b 1
if exist Game.exe if /i "%hash%"=="4f23e6f6c12e3b397ffa57c8040b3786b27b22dc356f3d1c9aa7fce56698dda3" exit /b 1
if /i "%hash%"=="4f23e6f6c12e3b397ffa57c8040b3786b27b22dc356f3d1c9aa7fce56698dda3" set "fonts=1252"
if /i "%hash%"=="2ab393a126a23bb69176fa4820e8a8164db59c70d93476c4a8ef156e58f31365" set "fonts=1251"
if /i "%hash%"=="23d4adcc43b9d38982ef104aa1b8576a27c78a2736a3852f2624f2e6a2415d6f" set "fonts=1251"
if exist Game.exe if "%fonts%"=="1251" exit /b 1
if not defined fonts echo Unknown executable. Skipping fonts and text.
if defined fonts if not exist GFX\Font\ exit /b 1
exit /b 0

:verify
call :hash %1 || exit /b 1
if /i "%hash%"=="%2" exit /b 0
echo Missing or unexpected file: %~1
exit /b 1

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
rem Do not follow junctions or symbolic links when changing game files.
set "attrs=%~a1-"
if not "%attrs:l=%"=="%attrs%" exit /b 1
exit /b 0

:rollback
echo Installation failed. Restoring original files...
for %%F in (%changed%) do (
    if exist "%%F" del "%%F"
    if exist "FixBackup\%%F" move "FixBackup\%%F" "%%F" >nul || goto failed
)
del FixBackup\Originals.txt FixBackup\Installed.txt FixBackup\Traces.txt 2>nul
for /d %%D in (FixBackup\Game_Inf\GameText\*) do rd "%%D"
for %%D in (Game_Inf\GameText Game_Inf GFX\Font GFX\Textures GFX) do rd "FixBackup\%%D" 2>nul
rd FixBackup
goto failed

:previous
echo Remove the previous Fix with its own uninstaller first.
:failed
echo Installation stopped. Check the game folder, backups and file permissions.
pause
exit /b 1
