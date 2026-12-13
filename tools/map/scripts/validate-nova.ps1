$f = "C:\Program Files (x86)\Steam\steamapps\common\Haegemonia Legions of Iron\Game_Inf\Levels\Level Multiplayer Nova\level.inf"
$l = Get-Content -LiteralPath $f
"braces: open $(($l | Where-Object {$_ -match '^\s*\{'}).Count) close $(($l | Where-Object {$_ -match '^\s*\}'}).Count)"

$sys = ""
$sunPos = @{}
$jn = @{}
for ($i = 0; $i -lt $l.Length; $i++) {
    if ($l[$i] -match '^\t\[([^]]+)\]$') { $sys = $Matches[1] }
    if ($l[$i] -match '^\t{3}\[([a-z0-9_]+)\]$') {
        $id = $Matches[1]
        $end = [Math]::Min($i + 8, $l.Length - 1)
        $ctx = $l[($i + 1)..$end]
        if (($ctx -join "`n") -match 'Base=JumpNode') {
            $on = (($ctx | Where-Object { $_ -match 'OtherNode=' }) -replace 'OtherNode=', '').Trim()
            $p = (($ctx | Where-Object { $_ -match '^\t{4}Pos=' }) -replace '^\s*Pos=', '').Trim()
            $jn[$id] = @($on, $p, $sys)
        }
    }
    if ($l[$i] -match '^\t{4}Base=(Sun|BlueSun|RedSun|RedSun_big|RedSunFlare)$') {
        $end = [Math]::Min($i + 6, $l.Length - 1)
        $p = (($l[($i + 1)..$end] | Where-Object { $_ -match '^\t{4}Pos=' }) -replace '^\s*Pos=', '').Trim()
        $sunPos[$sys] = $p
    }
}

function Dist([string]$a, [string]$b) {
    $pa = $a -split ','; $pb = $b -split ','
    $dx = [double]$pa[0] - [double]$pb[0]
    $dy = [double]$pa[1] - [double]$pb[1]
    $dz = [double]$pa[2] - [double]$pb[2]
    return [math]::Round([math]::Sqrt($dx * $dx + $dy * $dy + $dz * $dz))
}

$bad = 0
foreach ($k in ($jn.Keys | Sort-Object)) {
    $on = $jn[$k][0]
    $rev = $jn[$on]
    $ok = ($null -ne $rev -and $rev[0] -eq $k)
    $sysName = $jn[$k][2]
    $sp = $sunPos[$sysName]
    $d = Dist $jn[$k][1] $sp
    "{0,-22} <-> {1,-22} {2}  sun={3}  dist-from-sun={4}" -f $k, $on, $(if ($ok) { "OK " } else { "BAD" }), $sp, $d
    if (-not $ok) { $bad++ }
}
"problems: $bad"

"=== sun positions:"
foreach ($k in ($sunPos.Keys | Sort-Object)) { "{0,-22} sun at {1}" -f $k, $sunPos[$k] }
