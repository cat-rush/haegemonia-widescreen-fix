# Haegemonia: Legions of Iron - Widescreen Fix 1.2
param([Parameter(Mandatory=$true)][ValidateSet('Install','Restore')][string]$Action,
      [string]$GameDir)
$ErrorActionPreference = 'Stop'
$manifest = '4c40b07ec7bea8f67716f72be4d038630cd88ea625302a9b04f4b142f61925a9'
if (Get-Process -Name Game,Hgm -ErrorAction SilentlyContinue) { throw 'Close the game and launcher first.' }
if (!$GameDir) { $GameDir = Read-Host 'Game folder (containing Game.exe or Hgm.exe)' }
$game = (Get-Item -LiteralPath $GameDir.Trim().Trim('"')).FullName
$backup = Join-Path $game 'Nx-Fix-1.2-Backup'
$install = $Action -eq 'Install'

function CheckFolder($path) {
    $item = Get-Item -Force -LiteralPath $path
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a regular folder: $path"
    }
}
function Digest($path) {
    if (!(Test-Path -LiteralPath $path)) { return '-' }
    $attrs = [IO.File]::GetAttributes($path)
    if ($attrs -band ([IO.FileAttributes]::ReparsePoint -bor [IO.FileAttributes]::Directory)) {
        throw "Expected a regular file: $path"
    }
    (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash
}
function Verify($path,$expected) {
    if ((Digest $path) -ne $expected) { throw "Missing or changed file: $path" }
}

$dirs = @('', 'GFX', 'GFX\Font', 'GFX\Textures', 'GFX\Interface', 'GFX\Interface\Messages',
          'Shaders', 'Shaders\Materials')
CheckFolder $game
$steam = Digest "$game\Game.exe"
$hgm = Digest "$game\Hgm.exe"
$cp = 1252
switch ($hgm) {
    '4f23e6f6c12e3b397ffa57c8040b3786b27b22dc356f3d1c9aa7fce56698dda3' { $edition = 'GOG' }
    '2ab393a126a23bb69176fa4820e8a8164db59c70d93476c4a8ef156e58f31365' { $edition = 'Russian 1.07'; $cp = 1251 }
    default {
        if ($steam -ne '54e0f8f7571e04e4793a4496e437c1d1e51066d98b0366ebda384c695843cd52') {
            throw 'Select a supported Steam, GOG or Russian 1.07 installation.'
        }
        $edition = 'Steam'
    }
}
if ($edition -ne 'Steam' -and $steam -ne '-') { throw 'Conflicting game editions.' }
if ($edition -ne 'Russian 1.07') { $dirs += @('Game_Inf','Game_Inf\GameText') }
foreach ($dir in $dirs) { CheckFolder "$game\$dir" }
$logo = 'GFX/Interface/MainMenu/Haegemonia.png'
$cleanupDirs = $dirs.Clone()
[array]::Reverse($cleanupDirs)
if ($install) {
    if (Test-Path -LiteralPath $backup) { throw 'Use Restore.bat from the previous package first.' }
    Verify "$game\binkw32.dll" '892a51c4056efcb22297a3b44a3491e3f5888f28b08ed1b17030f24acffedb44'
    Verify "$game\Inf\Prism\Start.inf" '60aebc088e73412170732a39c1e81d9116f3322aef47e600f0ecdd6ef83f8de8'
    Verify "$game\hggameplay.dll" '-'
}

# Only the pinned package list determines destination paths, never the backup.
$list = Join-Path $PSScriptRoot 'Files.sha256'
Verify $list $manifest
$files = [ordered]@{}
foreach ($line in [IO.File]::ReadAllLines($list)) {
    if ($line -notmatch '^([0-9a-f]{64})  (.+)$') { throw 'Invalid package list.' }
    $hash = $Matches[1]; $name = $Matches[2]
    if ($edition -eq 'Russian 1.07' -and $name.StartsWith('Payload/Game_Inf/GameText/')) { continue }
    if ($name -eq "Payload/$logo") {
        if ($edition -eq 'Russian 1.07') { continue }
        CheckFolder "$game\GFX\Interface\MainMenu"
    }
    $source = Join-Path $PSScriptRoot $name
    if ($install) { Verify $source $hash }
    if ($name.StartsWith('Payload/')) { $relative = $name.Substring(8) }
    elseif ($name.StartsWith("Fonts/$cp/")) { $relative = 'GFX/Font/' + [IO.Path]::GetFileName($name) }
    else { continue }
    if ($relative -eq 'hghook.ini') {
        if (!$install -or (Digest "$game\hghook.ini") -ne '-') { continue }
    }
    $files.Add($relative, @{Source=$source; Hash=$hash})
}
# Quarantine the original dgVoodoo pair, but do not guess at other wrappers.
$files.Add('d3d9.dll', @{Hash='-'})
$textList = 'Game_Inf/GameText/gametexts.inf'
$names = 'Game_Inf/GameText/MISSING.txt'
$allowed = @{
    'd3d8.dll' = @('-', 'efa7d296a9d9cd496c8a32f59fa1d844b32dabb20f252a09b74fc30231acecd5', $files['d3d8to9.dll'].Hash, $files['d3d8.dll'].Hash)
    'd3d8to9.dll' = @('-', $files['d3d8to9.dll'].Hash)
    'd3d9.dll' = @('-', '54a8d4e0ba664e8d2067ed7e3d76b18215f5ef58eb278feeedfe00ec4167fc4d')
}
if ($install -and $edition -ne 'Russian 1.07') {
    # Steam verification can leave the old 1.1 name table beside a stock list.
    $allowed[$textList] = @('e5f4a975d7e148f8de5cf16105b85d3123b3729e4d54904245deb8d270f3628b', $files[$textList].Hash)
    $allowed[$names] = @('-', '608a9e143a740d40588050039b6ab12d2e2aec97c7d56d0d017789d2c304ce2c', $files[$names].Hash)
    if ((Digest "$game\$textList") -eq $files[$textList].Hash -and (Digest "$game\$names") -eq '-') {
        throw 'The existing gametexts.inf requires MISSING.txt. Restore the original game files first.'
    }
}
$record = "$backup\Originals.txt"
$header = "$manifest  $edition"
if (!$install) {
    foreach ($dir in $dirs) { CheckFolder "$backup\$dir" }
    if ((Digest $record) -eq '-') { throw 'Missing backup record.' }
    $lines = [IO.File]::ReadAllLines($record)
    if ($lines.Count -ne $files.Count+1 -or $lines[0] -ne $header) { throw 'Use the matching Restore.bat.' }
}
$ledger = @($header)
foreach ($name in $files.Keys) {
    $file = $files[$name]
    $file.Path = Join-Path $game $name
    $file.Saved = Join-Path $backup $name
    $file.Before = Digest $file.Path
    if ($name -eq $logo) {
        # Only own a PNG we added. Never copy an existing logo into the backup.
        if ($install) {
            $file.Skip = $file.Before -ne '-'
            $ledger += $(if ($file.Skip) { "keep  $name" } else { "-  $name" })
        } else {
            $entry = $lines[$ledger.Count]
            if ($entry -notin @("keep  $name", "-  $name")) { throw 'Use the matching Restore.bat.' }
            $ledger += $entry
            $file.Skip = $entry -eq "keep  $name" -or $file.Before -ne $file.Hash
            $file.Hash = '-'
        }
        continue
    }
    if ($install) {
        if ($allowed.ContainsKey($name) -and $file.Before -notin $allowed[$name]) {
            throw "Back up and move the unrecognized $name out of the game folder first."
        }
        if ($name -ne 'hghook.ini') { $ledger += "$($file.Before)  $name" }
    } else {
        Verify $file.Path $file.Hash
        $file.Source = $file.Saved
        $file.Hash = Digest $file.Saved
        $ledger += "$($file.Hash)  $name"
        if ($lines[$ledger.Count-1] -ne $ledger[-1]) { throw "Changed backup: $name" }
    }
}

# Keep an undo log of successful moves until the complete replacement verifies.
$temp = Join-Path $game ('.nx-fix-' + [guid]::NewGuid().ToString('N'))
$undo = [Collections.Stack]::new()
function MoveChecked($from,$to) {
    [IO.File]::Move($from,$to)
    $undo.Push(@($to,$from))
}
$createdBackup = $false
$null = [IO.Directory]::CreateDirectory($temp)
try {
    if ($install) {
        $null = New-Item -Path $backup -ItemType Directory
        $createdBackup = $true
        foreach ($dir in $dirs) { $null = [IO.Directory]::CreateDirectory("$backup\$dir") }
        [IO.File]::WriteAllLines($record,[string[]]$ledger)
    }
    # Restore gametexts.inf before removing MISSING.txt, and message.BMOD
    # before removing glassframe.mat. The ledger keeps its install order.
    $plan = @($files.Values)
    if (!$install) { [array]::Reverse($plan) }
    foreach ($file in $plan) {
        if ($file.Skip) { continue }
        $file.Old = if ($install) { $file.Saved } else { Join-Path $temp ([guid]::NewGuid().ToString()) }
        $src = $file.Source
        if ($install -and $file.Hash -ne '-') {
            $src = Join-Path $temp ([guid]::NewGuid().ToString())
            [IO.File]::Copy($file.Source,$src)
            Verify $src $file.Hash
        }
        Verify $file.Path $file.Before
        if ($file.Before -ne '-') { MoveChecked $file.Path $file.Old }
        if ($file.Hash -ne '-') { MoveChecked $src $file.Path }
        Verify $file.Path $file.Hash
    }
} catch {
    while ($undo.Count) {
        $pair = $undo.Pop()
        [IO.File]::Move($pair[0],$pair[1])
    }
    if ($createdBackup) {
        [IO.File]::Delete($record)
        foreach ($dir in $cleanupDirs) {
            if ([IO.Directory]::Exists("$backup\$dir")) { [IO.Directory]::Delete("$backup\$dir") }
        }
    }
    [IO.Directory]::Delete($temp,$true)
    throw
}
if (!$install) {
    [IO.File]::Delete($record)
    foreach ($dir in $cleanupDirs) { [IO.Directory]::Delete("$backup\$dir") }
}
[IO.Directory]::Delete($temp,$true)
"Fix 1.2 - $edition - $Action complete."
