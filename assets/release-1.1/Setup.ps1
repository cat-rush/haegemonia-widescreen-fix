#requires -Version 5.1
param([Parameter(Mandatory)][ValidateSet('Install','Uninstall')][string]$Action,
      [string]$GameDir)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
$payload = Join-Path $PSScriptRoot 'Payload'
$backupName = 'Nx-Widescreen-1.1-Backup'
$gameHash = '54E0F8F7571E04E4793A4496E437C1D1E51066D98B0366EBDA384C695843CD52'
$binkHash = '892A51C4056EFCB22297A3B44A3491E3F5888F28B08ED1B17030F24ACFFEDB44'
$manifestHash = 'cd266e125c86e28a8723e4fecf649f14140d77d4df32838646d515bf2f0ee659'
$textList = 'Game_Inf\GameText\gametexts.inf'
$sharedNames = 'Game_Inf\GameText\MISSING.txt'
$stockListHash = 'e5f4a975d7e148f8de5cf16105b85d3123b3729e4d54904245deb8d270f3628b'
$fraktalHash = 'c0a665ad298272aa8e73b3ad183b86b12a147c3425273ad8c95bbb4bab18cfa5'

function Find-Game {
    $steam = Get-ItemPropertyValue 'HKCU:\Software\Valve\Steam' SteamPath -ErrorAction SilentlyContinue
    $locations = @($PSScriptRoot, (Split-Path $PSScriptRoot))
    $libraries = @($steam, "${env:ProgramFiles(x86)}\Steam")
    if ($steam -and [IO.File]::Exists("$steam\steamapps\libraryfolders.vdf")) {
        foreach ($line in [IO.File]::ReadLines("$steam\steamapps\libraryfolders.vdf")) {
            if ($line -match '^\s*"path"\s+"(.+)"') { $libraries += $Matches[1].Replace('\\','\') }
        }
    }
    foreach ($lib in $libraries) {
        if ($lib) { $locations += "$lib\steamapps\common\Haegemonia Legions of Iron" }
    }
    foreach ($dir in $locations) {
        if ([IO.File]::Exists("$dir\Game.exe") -and [IO.Directory]::Exists("$dir\GFX")) { return $dir }
    }
}

function Hash-File($path) {
    if ([IO.Directory]::Exists($path)) { throw "Expected a file, found a folder: $path" }
    if (![IO.File]::Exists($path)) { return '-' }
    return (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
}

function Check-Path($root, $name) {
    $path = $root
    foreach ($part in $name.Split('\')) {
        $path = Join-Path $path $part
        if ((Test-Path -LiteralPath $path) -and
            ([IO.File]::GetAttributes($path) -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Linked files or folders are not supported: $path"
        }
    }
}

function Copy-Checked($source, $dest, $hash) {
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
    [IO.File]::Copy($source, $dest, $false)
    # File.Copy inherits read-only from the source. Keep setup-owned copies removable.
    [IO.File]::SetAttributes($dest, [IO.FileAttributes]::Normal)
    if ((Hash-File $dest) -ne $hash) { throw "Copy verification failed: $dest" }
}

# Replace one file at a time. Never truncate a file if a copy fails.
function Set-GameFile($name, $source, $hash) {
    $dest = Join-Path $game $name
    if ((Hash-File $dest) -eq $hash) { return }
    if ($hash -eq '-') {
        [IO.File]::Delete($dest)
    } else {
        $tmp = "$dest.$([guid]::NewGuid().ToString('N')).tmp"
        try {
            Copy-Checked $source $tmp $hash
            if ([IO.File]::Exists($dest)) { [IO.File]::Replace($tmp, $dest, [NullString]::Value) }
            else { [IO.File]::Move($tmp, $dest) }
        } finally { if ([IO.File]::Exists($tmp)) { [IO.File]::Delete($tmp) } }
    }
    if ((Hash-File $dest) -ne $hash) { throw "Verification failed: $dest" }
}

function Legacy-TextPath($language) {
    $languages = @{English='E'; German='G'; French='F'; Italian='I'; Spanish='S'}
    if (!$languages.Contains($language)) { throw "Unsupported language: $language" }
    return "Game_Inf\GameText\$language\GAMETEXT_PATCH_$($languages[$language]).txt"
}

function Check-GameText {
    # FraktalTMG's shared table is loaded by every language. Never replace a
    # custom list or create a backup that would restore a dangling reference.
    $list = Hash-File "$game\$textList"
    $missing = Hash-File "$game\$sharedNames"
    if ($list -notin @($stockListHash,$wanted[$textList])) {
        throw "Missing or custom $textList. Restore the original Steam file first."
    }
    if ($missing -notin @('-', $fraktalHash, $wanted[$sharedNames])) {
        throw "Custom $sharedNames found. Back up your changes and restore the stock GameText setup first."
    }
    if ($list -eq $wanted[$textList] -and $missing -eq '-') {
        throw 'gametexts.inf requires MISSING.txt. Restore the original manifest or the missing file before installing.'
    }
    foreach ($lang in 'English','German','French','Italian','Spanish') {
        $path = Legacy-TextPath $lang
        Check-Path $game $path
        if ([IO.File]::Exists("$game\$path") -and
            [IO.File]::ReadAllText("$game\$path") -match '(?im)^\[JAPAN_(94[1-9]|9[5-9]\d|10[0-4]\d|105[0-6])\]') {
            throw "Existing campaign names in $path. Remove the earlier name patch first (see MANUAL.txt)."
        }
    }
}

function Save-Originals {
    if (Test-Path -LiteralPath $backup) { throw "Backup exists. Run Uninstall.bat before reinstalling: $backup" }
    $stage = "$backup.$([guid]::NewGuid().ToString('N'))"
    [void][IO.Directory]::CreateDirectory($stage)
    try {
        $hashes = foreach ($name in $names) {
            $src = Join-Path $game $name
            $hash = Hash-File $src
            if ($hash -ne '-') { Copy-Checked $src (Join-Path $stage $name) $hash }
            $hash
        }
        [IO.File]::WriteAllLines("$stage\originals.txt", [string[]](@('SharedNames=1') + $hashes))
        [IO.File]::WriteAllText("$stage\checksum.txt", (Hash-File "$stage\originals.txt"))
        [IO.Directory]::Move($stage, $backup)
    } finally { if ([IO.Directory]::Exists($stage)) { [IO.Directory]::Delete($stage,$true) } }
}

function Restore-Originals([bool]$saveChanges) {
    Check-Path $game $backupName
    if (![IO.File]::Exists("$backup\checksum.txt")) { throw "No installer backup found in $game" }
    if ((Hash-File "$backup\originals.txt") -ne [IO.File]::ReadAllText("$backup\checksum.txt")) {
        throw "Damaged backup index: $backup"
    }
    $hashes = [IO.File]::ReadAllLines("$backup\originals.txt")
    # Legacy 1.1: 34 common hashes and optionally one language-specific file.
    # The new format adds the shared table, then its manifest, in that order.
    $names = @($wanted.Keys)
    $table = $null
    if ($hashes[0] -eq 'SharedNames=1') {
        $hashes = $hashes[1..($hashes.Count-1)]
    } else {
        # Pre-shared-table installers shipped v90. Only preserve real user edits.
        $wanted['binkw32.dll'] = 'b98762d955480993aa833b63a7f66ca1551bdaa90cc3b63c319a78ca4d19de4d'
        $wanted['hghook.ini'] = '2bc7d5227a3a8ce735ddd3cc66cba829487a931677591ce6e833105b050c1c07'
        $names = $names[0..33]
        if ($hashes[0] -match '^Language=(.+)$') {
            $table = Legacy-TextPath $Matches[1]
            $hashes = $hashes[1..($hashes.Count-1)]
        } elseif ($hashes.Count -eq 35) {
            $table = Legacy-TextPath 'English'
            $wanted[$table] = 'b927aae7f54378397c9e6b9df67f089b1b8f8278d212bc1fb26dc134e7cdd838'
        }
    }
    if ($table) {
        Check-Path $game $table
        $names += $table
    }
    if ($hashes.Count -ne $names.Count) { throw 'Backup is for a different file set.' }
    # Validate the entire backup before modifying the installation.
    for ($i=0; $i -lt $names.Count; $i++) {
        $name = $names[$i]
        Check-Path $backup $name
        if ((Hash-File (Join-Path $backup $name)) -ne $hashes[$i]) { throw "Backup mismatch: $name" }
    }
    if ($saveChanges) {
        if ($table -and [IO.File]::Exists("$backup\merged.sha256")) {
            $wanted[$table] = [IO.File]::ReadAllText("$backup\merged.sha256")
        }
        $changes = Join-Path $game ('Nx-Saved-Changes-' + [guid]::NewGuid().ToString('N').Substring(0,8))
        for ($i=0; $i -lt $names.Count; $i++) {
            $name = $names[$i]
            $src = Join-Path $game $name
            $now = Hash-File $src
            if ($now -notin @('-', $wanted[$name], $hashes[$i])) {
                Copy-Checked $src (Join-Path $changes $name) $now
            }
        }
        if ([IO.Directory]::Exists($changes)) { Write-Host "Saved later edits in $changes" }
    }
    for ($i=$names.Count-1; $i -ge 0; $i--) {
        $name = $names[$i]
        Set-GameFile $name (Join-Path $backup $name) $hashes[$i]
    }
    # Retire the verified backup atomically before cleaning up its files.
    $retired = "$backup.restored-$([guid]::NewGuid().ToString('N'))"
    [IO.Directory]::Move($backup, $retired)
    $backup = $retired
    # Only remove files recorded by this installer. Leave unrelated additions alone.
    foreach ($name in ($names + @('originals.txt','checksum.txt','merged.sha256'))) {
        $file = Join-Path $backup $name
        if ([IO.File]::Exists($file)) { [IO.File]::Delete($file) }
        $dir = [IO.Path]::GetDirectoryName($file)
        while ($dir -ne $backup -and [IO.Directory]::Exists($dir) -and ![IO.Directory]::GetFileSystemEntries($dir).Length) {
            [IO.Directory]::Delete($dir)
            $dir = [IO.Path]::GetDirectoryName($dir)
        }
    }
    if (![IO.Directory]::GetFileSystemEntries($backup).Length) { [IO.Directory]::Delete($backup) }
}

function Run-Setup {
    Write-Host "Haegemonia Widescreen Fix 1.1-v103-stable - $Action"
    if (!$GameDir) {
        $found = Find-Game
        if ($found) { Write-Host "Detected: $found" }
        $GameDir = (Read-Host 'Folder containing Game.exe (Enter accepts detected path)').Trim().Trim('"')
        if (!$GameDir) { $GameDir = $found }
    }
    if (!$GameDir) { throw 'No game directory selected.' }
    $game = (Get-Item -LiteralPath $GameDir).FullName
    $backup = Join-Path $game $backupName
    if (Get-Process -Name Game -ErrorAction SilentlyContinue) { throw 'Close Game.exe before continuing.' }
    if ($Action -eq 'Install') {
        if ((Hash-File "$game\Game.exe") -ne $gameHash -or ![IO.Directory]::Exists("$game\GFX")) {
            throw 'Select the supported Steam installation with Game.exe and GFX.'
        }
        if (Test-Path -LiteralPath $backup) { throw 'Already installed. Use Uninstall.bat first to protect the original backup.' }
    }
    $manifest = Join-Path $PSScriptRoot 'Files.sha256'
    if ((Hash-File $manifest) -ne $manifestHash) { throw 'Missing or damaged Files.sha256. Extract the complete ZIP again.' }
    $wanted = [ordered]@{'bink_orig.dll'=$binkHash}
    foreach ($name in 'D3D9.dll','D3DImm.dll','DDraw.dll','dgVoodoo.conf','dgVoodooCpl.exe') { $wanted[$name] = '-' }
    foreach ($line in [IO.File]::ReadAllLines($manifest)) {
        $name = $line.Substring(66).Replace('/','\')
        $wanted[$name] = $line.Substring(0,64)
        if ($Action -eq 'Install' -and (Hash-File (Join-Path $payload $name)) -ne $wanted[$name]) {
            throw "Missing or damaged payload: $name. Extract the complete ZIP again."
        }
    }
    $names = @($wanted.Keys)
    if ($names[-2] -ne $sharedNames -or $names[-1] -ne $textList) { throw 'Invalid GameText installation order.' }
    foreach ($name in $names) { Check-Path $game $name }
    Write-Host "Destination: $game"
    if ($Action -eq 'Uninstall') {
        if (![IO.Directory]::Exists($backup)) { throw 'No installer backup found. Check the game folder.' }
        if ((Read-Host 'Restore the files from before this installation? [y/N]') -ne 'y') { return }
        Restore-Originals $true
        Write-Host 'Uninstalled. Previous game files restored and verified.'
        return
    }
    Check-GameText
    $orig = Hash-File "$game\bink_orig.dll"
    if ($orig -ne $binkHash -and ($orig -ne '-' -or (Hash-File "$game\binkw32.dll") -ne $binkHash)) {
        throw 'Original Steam Bink DLL not found or bink_orig.dll is incorrect. Check your backup or verify the game in Steam.'
    }
    Write-Host 'Setup backs up affected files, replaces the local graphics wrappers and installs the release settings.'
    if ((Read-Host 'Install now? [y/N]') -ne 'y') { return }
    Save-Originals
    try {
        foreach ($name in $names) {
            $source = Join-Path $payload $name
            if ($name -eq 'bink_orig.dll') { $source = Join-Path $backup 'binkw32.dll' }
            Set-GameFile $name $source $wanted[$name]
        }
        foreach ($name in $names) {
            if ((Hash-File (Join-Path $game $name)) -ne $wanted[$name]) { throw "Final verification failed: $name" }
        }
    } catch {
        $failure = $_.Exception.Message
        Write-Host "Install failed: $failure. Restoring previous files..."
        Restore-Originals $false
        throw 'Installation rolled back.'
    }
    Write-Host "Installed and verified. Keep this backup for Uninstall.bat: $backup"
}

try { Run-Setup } catch { Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
exit 0
