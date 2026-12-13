#requires -Version 5.1
param([Parameter(Mandatory)][ValidateSet('Install','Uninstall')][string]$Action,
      [string]$GameDir)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
$payload = Join-Path $PSScriptRoot 'Payload'
$backupName = 'Nx-Widescreen-1.1-Backup'
$gameHash = '54E0F8F7571E04E4793A4496E437C1D1E51066D98B0366EBDA384C695843CD52'
$binkHash = '892A51C4056EFCB22297A3B44A3491E3F5888F28B08ED1B17030F24ACFFEDB44'
$manifestHash = '0f2c972515233dda4e6f5049301f6b0c7714690e78fe524a32213d7e899a990b'
$translations = Join-Path $PSScriptRoot 'CampaignNames.tsv'
$translationHash = '120dc81674e44ad0bda38341fbefb1a85f9ee139b30fff460dba1aa5b7284957'
$languages = [ordered]@{English='E'; German='G'; French='F'; Italian='I'; Spanish='S'}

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

function Text-Path($language) {
    if (!$languages.Contains($language)) { throw "Unsupported language: $language" }
    return "Game_Inf\GameText\$language\GAMETEXT_PATCH_$($languages[$language]).txt"
}

function Find-Language {
    # More than one text folder can be present in a single Steam depot.
    $available = @(foreach ($lang in $languages.Keys) {
        $table = Text-Path $lang
        if ([IO.File]::Exists("$game\$table") -or
            [IO.File]::Exists("$game\Game_Inf\GameText\$lang\GAMETEXT_$($languages[$lang]).txt")) { $lang }
    })
    if (!$available.Count) { throw 'No supported GameText tables found. Check the game folder and Steam download.' }
    $common = Split-Path $game
    $acf = Join-Path (Split-Path $common) 'appmanifest_294770.acf'
    if ((Split-Path $common -Leaf) -eq 'common' -and [IO.File]::Exists($acf)) {
        $config = [IO.File]::ReadAllText($acf)
        $install = [regex]::Match($config, '(?i)"installdir"\s*"([^"]+)"')
        if ($install.Groups[1].Value -eq (Split-Path $game -Leaf)) {
            foreach ($section in 'MountedConfig','UserConfig') {
                $match = [regex]::Match($config, '(?i)"' + $section + '"\s*\{[^{}]*?"language"\s*"([^"]+)"')
                if (!$match.Success) { continue }
                $selected = $match.Groups[1].Value
                foreach ($lang in $available) { if ($lang -eq $selected) { return $lang } }
                throw "Steam selected '$selected' but its GameText files are unavailable. Finish the Steam download first."
            }
        }
    }
    if ($available.Count -eq 1) { return $available[0] }
    $gfx = @($available | Where-Object { [IO.Directory]::Exists("$game\GFX_$_") })
    if ($gfx.Count -eq 1) { return $gfx[0] }
    $choice = Read-Host "Multiple languages detected. Type the active language ($($available -join ', '))"
    foreach ($lang in $available) { if ($choice.Trim() -eq $lang) { return $lang } }
    throw 'No matching language selected.'
}

function Read-GameText($path) {
    if (![IO.File]::Exists($path)) { return '' }
    $bytes = [IO.File]::ReadAllBytes($path)
    if ($bytes -contains 0) { throw "Unsupported GameText encoding: $path" }
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 239 -and $bytes[1] -eq 187 -and $bytes[2] -eq 191) {
        return [Text.Encoding]::UTF8.GetString($bytes,3,$bytes.Length-3)
    }
    return [Text.Encoding]::GetEncoding(1252).GetString($bytes)
}

function Merge-Names($original, $dest) {
    $folder = "$game\Game_Inf\GameText\$language"
    $code = $languages[$language]
    $keys = @{}
    foreach ($path in @("$folder\Dialogue_$code.txt", "$folder\GAMETEXT_$code.txt", "$folder\GAMETEXT_NEW_$code.txt", $original)) {
        $text = Read-GameText $path
        foreach ($m in [regex]::Matches($text, '(?m)^\[([^\]\r\n]+)\][ \t]*\r?\n([^\r\n]*)')) {
            $keys[$m.Groups[1].Value] = $m.Groups[2].Value.Trim()
        }
    }
    # Prefer the game's own spelling from the active language for known characters.
    $native = @{969='INIT_08';975='INIT_05';1003='INIT_12';1004='INIT_07';1028='PR_N_MINEL'}
    $namesById = @{}
    foreach ($row in (Import-Csv -LiteralPath $translations -Delimiter "`t" -Encoding UTF8)) {
        foreach ($id in $row.IDs.Split(',')) { $namesById.Add([int]$id, $row.$language) }
    }
    $extra = foreach ($id in 941..1056) {
        if (!$namesById[$id]) { throw "Missing translation: $language JAPAN_$id" }
        if ($keys.ContainsKey("JAPAN_$id")) { continue }
        $label = $namesById[$id]
        if ($native.ContainsKey($id) -and $keys[$native[$id]] -and $keys[$native[$id]] -notmatch '^[\[#]') {
            $label = $keys[$native[$id]]
        }
        "[JAPAN_$id]`r`n$label`r`n"
    }
    # Copy existing bytes verbatim, then append in the table's encoding.
    $encoding = [Text.Encoding]::GetEncoding(1252)
    if ([IO.File]::Exists($original)) {
        $bytes = [IO.File]::ReadAllBytes($original)
        [IO.File]::WriteAllBytes($dest, $bytes)
        if ($bytes.Length -ge 3 -and $bytes[0] -eq 239 -and $bytes[1] -eq 187 -and $bytes[2] -eq 191) {
            $encoding = [Text.Encoding]::UTF8
        }
        if ($extra -and $bytes.Length -and $bytes[-1] -ne 10) { [IO.File]::AppendAllText($dest, "`r`n", $encoding) }
    }
    [IO.File]::AppendAllText($dest, ($extra -join ''), $encoding)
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
        # The language is covered by the same checksum as the ordered file hashes.
        [IO.File]::WriteAllLines("$stage\originals.txt", [string[]](@("Language=$language") + $hashes))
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
    # Restore the original selection, even if Steam now mounts another language.
    # Earlier 1.1 backups contain just 34 common hashes, or 35 including English.
    $names = $commonNames
    $table = $null
    if ($hashes[0] -match '^Language=(.+)$') {
        $table = Text-Path $Matches[1]
        $hashes = $hashes[1..($hashes.Count-1)]
    } elseif ($hashes.Count -eq ($commonNames.Count + 1)) {
        $table = Text-Path 'English'
        $wanted[$table] = 'b927aae7f54378397c9e6b9df67f089b1b8f8278d212bc1fb26dc134e7cdd838'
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
    Write-Host "Haegemonia Widescreen Fix 1.1-v90-stable - $Action"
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
    $commonNames = @($wanted.Keys)
    if ($Action -eq 'Install') {
        if ((Hash-File $translations) -ne $translationHash) { throw 'Missing or damaged CampaignNames.tsv. Extract the complete ZIP again.' }
        $language = Find-Language
        $table = Text-Path $language
        $wanted[$table] = '-'
        Write-Host "Campaign names: $language ($table)"
    }
    $names = @($wanted.Keys)
    foreach ($name in $names) { Check-Path $game $name }
    Write-Host "Destination: $game"
    if ($Action -eq 'Uninstall') {
        if (![IO.Directory]::Exists($backup)) { throw 'No installer backup found. Check the game folder.' }
        if ((Read-Host 'Restore the files from before this installation? [y/N]') -ne 'y') { return }
        Restore-Originals $true
        Write-Host 'Uninstalled. Previous game files restored and verified.'
        return
    }
    $orig = Hash-File "$game\bink_orig.dll"
    if ($orig -ne $binkHash -and ($orig -ne '-' -or (Hash-File "$game\binkw32.dll") -ne $binkHash)) {
        throw 'Original Steam Bink DLL not found or bink_orig.dll is incorrect. Check your backup or verify the game in Steam.'
    }
    Write-Host 'Setup backs up affected files, replaces the local graphics wrappers and installs the release settings.'
    if ((Read-Host 'Install now? [y/N]') -ne 'y') { return }
    Save-Originals
    $merged = $null
    try {
        $merged = [IO.Path]::GetTempFileName()
        Merge-Names "$backup\$table" $merged
        $wanted[$table] = Hash-File $merged
        [IO.File]::WriteAllText("$backup\merged.sha256", $wanted[$table])
        foreach ($name in $names) {
            $source = Join-Path $payload $name
            if ($name -eq $table) { $source = $merged }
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
    } finally {
        if ($merged) { [IO.File]::Delete($merged) }
    }
    Write-Host "Installed and verified. Keep this backup for Uninstall.bat: $backup"
}

try { Run-Setup } catch { Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
exit 0
