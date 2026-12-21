# Haegemonia: Legions of Iron - Widescreen Fix 1.2
param([Parameter(Mandatory=$true)][ValidateSet('Install','Restore')][string]$Action,
      [string]$GameDir)
$ErrorActionPreference = 'Stop'
$manifest = '6b140c33256c706e88d07b7b2ab69687c61e0b2c996ef3cccd9696fce5a4a68e'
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

# Steam and GOG share the same original nine-language list.
$textList = 'Game_Inf/GameText/gametexts.inf'
$names = 'Game_Inf/GameText/MISSING.txt'
$originalList = 'e5f4a975d7e148f8de5cf16105b85d3123b3729e4d54904245deb8d270f3628b'
$updatedList = 'f95599f628a6a7ffc6d1c32629e68f1579df7ad1f82238945217f6f802e6ae66'

function AddNameTable([byte[]]$data) {
    # Compiled INF: add one GameText record per language. The encoder interns
    # strings on first use, so the new path follows the first language's paths.
    $pool = [BitConverter]::ToInt32($data,4)
    $languages = [BitConverter]::ToInt32($data,22)
    $insert = 7
    $nameBytes = [Text.Encoding]::ASCII.GetBytes("game_inf/gametext/MISSING.txt`0")
    $stream = [IO.MemoryStream]::new()
    $w = [IO.BinaryWriter]::new($stream)
    try {
        $w.Write($data,0,4)
        $w.Write([int]($pool + 6*$languages))
        $w.Write($data,8,18)
        $pos = 26
        for ($i=0; $i -lt $languages; $i++) {
            $id = [BitConverter]::ToUInt16($data,$pos)
            if ($id -ge $insert) { $id++ }
            $w.Write([uint16]$id)
            $count = [BitConverter]::ToInt32($data,$pos+2)
            $w.Write([int]($count+1))
            $w.Write([int]0)
            $pos += 10
            for ($j=0; $j -lt $count; $j++) {
                $w.Write($data,$pos,4)
                $id = [BitConverter]::ToUInt16($data,$pos+4)
                if ($id -ge $insert) { $id++ }
                $w.Write([uint16]$id)
                $pos += 6
            }
            $w.Write($data,$pos-6,4)
            $w.Write([uint16]$insert)
        }
        if ($pos -ne $pool) { throw 'Unexpected language list layout.' }
        $w.Write([int]([BitConverter]::ToInt32($data,$pool)+1))
        $pos += 4
        for ($i=0; $i -lt $insert; $i++) { $pos = [Array]::IndexOf($data,[byte]0,$pos)+1 }
        $w.Write($data,$pool+4,$pos-$pool-4)
        $w.Write($nameBytes)
        $w.Write($data,$pos,$data.Length-$pos)
        return ,$stream.ToArray()
    } finally { $w.Dispose(); $stream.Dispose() }
}

$dirs = @('', 'GFX', 'GFX\Font', 'GFX\Textures')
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
    if ($name.StartsWith('Payload/')) { $relative = $name.Substring(8) }
    elseif ($name.StartsWith("Fonts/$cp/")) { $relative = 'GFX/Font/' + [IO.Path]::GetFileName($name) }
    else { continue }
    if ($relative -eq 'hghook.ini') {
        if (!$install -or (Digest "$game\hghook.ini") -ne '-') { continue }
    }
    $source = Join-Path $PSScriptRoot $name
    if ($install) { Verify $source $hash }
    $files.Add($relative, @{Source=$source; Hash=$hash})
    if ($relative -eq $names) {
        # Install the names before their reference, reverse that order on restore.
        $files.Add($textList, @{Hash=$updatedList; Generated=$true})
    }
}
# Quarantine the original dgVoodoo pair, but do not guess at other wrappers.
$files.Add('d3d9.dll', @{Hash='-'})
$allowed = @{
    'd3d8.dll' = @('-', 'efa7d296a9d9cd496c8a32f59fa1d844b32dabb20f252a09b74fc30231acecd5', $files['d3d8to9.dll'].Hash, $files['d3d8.dll'].Hash)
    'd3d8to9.dll' = @('-', $files['d3d8to9.dll'].Hash)
    'd3d9.dll' = @('-', '54a8d4e0ba664e8d2067ed7e3d76b18215f5ef58eb278feeedfe00ec4167fc4d')
}
if ($install -and $edition -ne 'Russian 1.07') {
    # Steam verification can leave the old 1.1 name table beside a stock list.
    $allowed[$textList] = @($originalList, $updatedList)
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
    if ($install) {
        if ($allowed.ContainsKey($name) -and $file.Before -notin $allowed[$name]) {
            if ($name -eq $textList) { throw 'Missing or customized gametexts.inf. Restore the original game file first.' }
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
        if ($files.Contains($textList)) {
            $inf = $files[$textList]
            $inf.Source = Join-Path $temp 'gametexts.inf'
            [IO.File]::Copy($inf.Path,$inf.Source)
            Verify $inf.Source $inf.Before
            if ($inf.Before -eq $originalList) {
                $patched = AddNameTable ([IO.File]::ReadAllBytes($inf.Source))
                [IO.File]::WriteAllBytes($inf.Source,$patched)
            }
            Verify $inf.Source $updatedList
        }
        $null = New-Item -Path $backup -ItemType Directory
        $createdBackup = $true
        foreach ($dir in $dirs) { $null = [IO.Directory]::CreateDirectory("$backup\$dir") }
        [IO.File]::WriteAllLines($record,[string[]]$ledger)
    }
    # Restore gametexts.inf before removing MISSING.txt.
    $plan = @($files.Values)
    if (!$install) { [array]::Reverse($plan) }
    foreach ($file in $plan) {
        $file.Old = if ($install) { $file.Saved } else { Join-Path $temp ([guid]::NewGuid().ToString()) }
        $src = $file.Source
        if ($install -and !$file.Generated -and $file.Hash -ne '-') {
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
