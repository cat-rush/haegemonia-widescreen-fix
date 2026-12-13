# Generates "Level Multiplayer Nova" - 5 star systems, 3 player empires (FFA web)
# Chaotic 8-jump web: Sarnath-Ikur-Volkov-Keshara-Basten with cross-links,
# Ikur = central 4-link hub. Empires own a home + colony planet each.
# .grd files are dummies copied from the stock map, .scp is a dummy copy of friends.scp.
# =============================================================================
param(
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\Haegemonia Legions of Iron",
    [string]$MapName = "Nova"
)

$ErrorActionPreference = "Stop"

$LevelsDir = Join-Path $GameDir "Game_Inf\Levels"
$SourceMap = Join-Path $LevelsDir "Level Multiplayer Friends"
$DestMap   = Join-Path $LevelsDir "Level Multiplayer $MapName"

if (-not (Test-Path -LiteralPath (Join-Path $SourceMap "level.inf"))) {
    throw "Source map not found: $SourceMap"
}

# ---------------------------------------------------------------------------
# Read the stock level.inf and pull the [Planet types] and [Races] blocks verbatim
# ---------------------------------------------------------------------------
$srcLines = Get-Content -LiteralPath (Join-Path $SourceMap "level.inf")

function Find-SectionIndex([string[]]$lines, [string]$pattern) {
    for ($i = 0; $i -lt $lines.Length; $i++) {
        if ($lines[$i] -match "^\[$pattern\]\s*$") { return $i }
    }
    throw "Section [$pattern] not found"
}

$iPlanet  = Find-SectionIndex $srcLines "Planet types"
$iRaces   = Find-SectionIndex $srcLines "Races"
$iInvents = Find-SectionIndex $srcLines "Inventions"

$planetTypesBlock = $srcLines[$iPlanet..($iRaces - 1)]
$racesBlock       = $srcLines[$iRaces..($iInvents - 1)]

# ---------------------------------------------------------------------------
# Small emitters
# ---------------------------------------------------------------------------
$sb = New-Object System.Collections.Generic.List[string]

function Out([int]$tabs, [string]$text) { $script:sb.Add(("`t" * $tabs) + $text) }

function Emit-NameBlock([int]$tabs, [string]$name, [bool]$quote = $false) {
    if ($name -match "[#\s']") { $quote = $true }
    $v = if ($quote) { '"' + $name + '"' } else { $name }
    Out $tabs "[Name]"
    Out $tabs "{"
    Out ($tabs + 1) "english=$v"
    Out ($tabs + 1) "german=$v"
    Out ($tabs + 1) "dutch=$v"
    Out ($tabs + 1) "french=$v"
    Out ($tabs + 1) "italian=$v"
    Out ($tabs + 1) "spanish=$v"
    Out $tabs "}"
}

function Emit-AutoRot([int]$tabs, [string]$speed, [string]$axis) {
    Out $tabs "[AutoRotation]"
    Out $tabs "{"
    Out ($tabs + 1) "RotateSpeed=$speed"
    Out ($tabs + 1) "RotateAxis=$axis"
    Out $tabs "}"
}

$SUN_POS  = "33801,3575,0"   # reference sun position (stock layout origin for entity offsets)
$gDelta   = "0,0,0"
$gScale   = 1.0
$gSunPos  = $SUN_POS

# transform an offset-style position: pos' = sunPos + (pos - SUN_POS) * scale
function Xform-Pos([string]$pos) {
    $p = $pos -split ','; $b = $SUN_POS -split ','; $s = $script:gSunPos -split ','
    $k = [double]$script:gScale
    $x = [double]$s[0] + (([double]$p[0] - [double]$b[0]) * $k)
    $y = [double]$s[1] + (([double]$p[1] - [double]$b[1]) * $k)
    $z = [double]$s[2] + (([double]$p[2] - [double]$b[2]) * $k)
    return "{0},{1},{2}" -f [int][Math]::Round($x), [int][Math]::Round($y), [int][Math]::Round($z)
}

function Shift-Pos([string]$pos, [string]$delta) {
    $p = $pos -split ','; $d = $delta -split ','
    $x = [double]$p[0] + [double]$d[0]
    $y = [double]$p[1] + [double]$d[1]
    $z = [double]$p[2] + [double]$d[2]
    return "{0},{1},{2}" -f [int][Math]::Round($x), [int][Math]::Round($y), [int][Math]::Round($z)
}

# --- planet / moon ---------------------------------------------------------
function Emit-Planet([hashtable]$p, [string]$name, [string]$orbits, [bool]$moon) {
    $base = if ($moon) { "PlanetMoon" } else { "Planet" }
    $diam = [double]$p.diameter
    $sc   = [Math]::Round($diam / 200.0, 3)
    $scs  = "$sc,$sc,$sc"
    $owner = if ($p.owner) { $p.owner } else { "NONE" }
    $pop   = if ($p.pop)   { $p.pop }   else { 0 }
    $pos   = Xform-Pos $p.pos

    Out 3 "[$($p.id)]"
    Out 3 "{"
    Out 4 "Base=$base"
    Out 4 "Type=$($p.type)"
    Out 4 "PlanetModelInfoName=$($p.model)"
    Out 4 "Owner=$owner"
    Out 4 "Race=$($p.race)"
    Out 4 "Pos=$pos"
    Out 4 "Diameter=$($p.diameter)"
    Out 4 "Population=$pop"
    Out 4 "OrbitsAround=`"$orbits`""
    if ($p.orbitroll) { Out 4 "OrbitRoll=$($p.orbitroll)" }
    Out 4 "Rot=$($p.rot)"
    Out 4 "Scale=$scs"
    Emit-NameBlock 4 $name
    Emit-AutoRot 4 $p.rotSpeed $p.rotAxis
    Out 3 "}"
}

# --- asteroid --------------------------------------------------------------
function Emit-Asteroid([hashtable]$a) {
    $pos = if ($a.abs) { $a.pos } else { Xform-Pos $a.pos }
    Out 3 "[$($a.id)]"
    Out 3 "{"
    Out 4 "Base=$($a.base)"
    Out 4 "Owner=NONE"
    Out 4 "Pos=$pos"
    Out 4 "Rot=$($a.rot)"
    Out 4 "Scale=$($a.scale)"
    Emit-NameBlock 4 "0"
    Emit-AutoRot 4 $a.rotSpeed $a.rotAxis
    Out 3 "}"
}

# --- mineable asteroid -----------------------------------------------------
function Emit-Mineable([hashtable]$m) {
    $pos = if ($m.abs) { $m.pos } else { Xform-Pos $m.pos }
    Out 3 "[$($m.id)]"
    Out 3 "{"
    Out 4 "Base=$($m.base)"
    Out 4 "Capacity=$($m.capacity)"
    Out 4 "Owner=NONE"
    Out 4 "Pos=$pos"
    Out 4 "Rot=$($m.rot)"
    Out 4 "Scale=$($m.scale)"
    Emit-NameBlock 4 "0"
    Emit-AutoRot 4 $m.rotSpeed $m.rotAxis
    Out 3 "}"
}

# --- wreck -----------------------------------------------------------------
function Emit-Wreck([hashtable]$w) {
    $pos = if ($w.abs) { $w.pos } else { Xform-Pos $w.pos }
    Out 3 "[$($w.id)]"
    Out 3 "{"
    Out 4 "Base=$($w.base)"
    Out 4 "Owner=NONE"
    Out 4 "Money=$($w.money)"
    Out 4 "Pos=$pos"
    Out 4 "Rot=$($w.rot)"
    Out 4 "Scale=1,1,1"
    Emit-NameBlock 4 "0"
    Emit-AutoRot 4 $w.rotSpeed $w.rotAxis
    Out 3 "}"
}

# --- micro asteroid field --------------------------------------------------
function Emit-Micro([hashtable]$m) {
    $pos = if ($m.abs) { $m.pos } else { Xform-Pos $m.pos }
    Out 3 "[$($m.id)]"
    Out 3 "{"
    Out 4 "Base=$($m.base)"
    Out 4 "Owner=NONE"
    Out 4 "Pos=$pos"
    Out 4 "Rot=$($m.rot)"
    Out 4 "Scale=1,1,1"
    Emit-NameBlock 4 "0"
    Out 3 "}"
}

# --- ambient (rings / nebulae / clouds) ------------------------------------
function Emit-Ambient([hashtable]$a) {
    $pos = if ($a.abs) { $a.pos } else { Xform-Pos $a.pos }
    Out 3 "[$($a.id)]"
    Out 3 "{"
    Out 4 "Base=$($a.base)"
    Out 4 "Owner=NONE"
    Out 4 "Pos=$pos"
    Out 4 "Rot=$($a.rot)"
    Out 4 "Scale=$($a.scale)"
    Emit-NameBlock 4 "0"
    Out 3 "}"
}

# --- jump node -------------------------------------------------------------
function Emit-JumpNode([hashtable]$j) {
    Out 3 "[$($j.id)]"
    Out 3 "{"
    Out 4 "Base=JumpNode"
    Out 4 "Owner=NONE"
    Out 4 "OtherNode=$($j.otherNode)"
    Out 4 "TravelTime=2"
    Out 4 "Pos=$($j.pos)"
    Out 4 "Rot=0,0,0,0"
    Out 4 "Scale=1,1,1"
    Out 4 "Alreadyused=1"
    Emit-NameBlock 4 $j.name $true
    Out 3 "}"
}

# --- whole system ----------------------------------------------------------
function Emit-System([hashtable]$sys) {
    $sunPos = if ($sys.sunPos) { $sys.sunPos } else { $SUN_POS }
    $script:gSunPos = $sunPos
    $script:gScale = if ($sys.scale) { [double]$sys.scale } else { 1.0 }
    $lightPos = Shift-Pos $sunPos "0,0,10000"

    Out 1 "[$($sys.systemName) system]"
    Out 1 "{"
    Out 2 "Base=SolarSystem"
    Out 2 "Ambient=$($sys.ambient)"
    Out 2 "Sun=$($sys.sun)"
    Emit-NameBlock 2 $sys.systemName
    Out 2 "[PointLight]"
    Out 2 "{"
    Out 3 "Diffuse=$($sys.lightDiffuse)"
    Out 3 "Specular=$($sys.lightSpecular)"
    Out 3 "Position=$lightPos"
    Out 2 "}"
    Out 2 "[Entities]"
    Out 2 "{"

    # background
    Out 3 "[background]"
    Out 3 "{"
    Out 4 "Base=$($sys.background)"
    Out 4 "Owner=NONE"
    Out 4 "Race=NONE"
    Out 4 "Pos=13640,-8601,8423"
    Out 4 "Rot=-0.7,-0.7,0.2,23"
    Out 4 "Scale=100,100,100"
    Out 3 "}"

    foreach ($m in $sys.micros) { Emit-Micro $m }

    # sun
    Out 3 "[$($sys.sun.ToLower())]"
    Out 3 "{"
    Out 4 "Base=$($sys.sunBase)"
    Out 4 "Owner=NONE"
    Out 4 "Scale=$($sys.sunScale)"
    Out 4 "Pos=$sunPos"
    Out 4 "Rot=0,0,0,0"
    Emit-NameBlock 4 $sys.sun
    Emit-AutoRot 4 "0" "0,0,0"
    Out 3 "}"

    foreach ($j in $sys.jumpNodes) { Emit-JumpNode $j }

    foreach ($a in $sys.ambientE) { Emit-Ambient $a }
    foreach ($a in $sys.asteroids) { Emit-Asteroid $a }
    foreach ($m in $sys.mineables) { Emit-Mineable $m }

    foreach ($p in $sys.planets) {
        Emit-Planet $p $p.name $sys.sun $false
        foreach ($mo in $p.moons) { Emit-Planet $mo $mo.name $p.name $true }
    }

    foreach ($w in $sys.wrecks) { Emit-Wreck $w }

    Out 2 "}"
    Out 1 "}"
}

# ---------------------------------------------------------------------------
# Map data: 5 systems, chaotic web (8 jump routes):
#   Sarnath-Ikur, Sarnath-Volkov, Sarnath-Basten
#   Ikur-Volkov, Ikur-Keshara, Ikur-Basten
#   Volkov-Keshara, Keshara-Basten
# Homes: Sarnath (E1), Volkov (E2), Keshara (E3). Ikur = 4-link hub.
# Layout rules: suns off-center, jump nodes scattered across the system space
# (never above/below the sun), interest zones far from the sun + a few
# deliberate hot-zone exceptions near the sun.
# ---------------------------------------------------------------------------
$sysHome1 = @{
    systemName = "Sarnath"; sun = "Sarnath"; sunBase = "Sun"; sunScale = "0.45,0.45,0.45"
    sunPos = "35000,25000,0"
    scale = 0.65
    ambient = "100,90,75"; background = "Background4"
    lightDiffuse = "255,230,210"; lightSpecular = "240,200,245"
    micros = @(
        @{ id = "micro_sar_1"; base = "MicroAsteroids_nagy";    pos = "-12000,-20000,0";    rot = "0.2,-0.3,-0.9,57" },
        @{ id = "micro_sar_2"; base = "MicroAsteroids_nagy";    pos = "94164,12916,-1731"; rot = "0,0,-1,63" },
        @{ id = "micro_sar_3"; base = "MicroAsteroids_kozepes"; pos = "87255,14272,0";     rot = "-0.4,-0.4,-0.8,80" },
        @{ id = "micro_sar_4"; base = "MicroAsteroids_kozepes"; pos = "-12000,16000,0";      rot = "0,0,-1,87" },
        @{ id = "micro_sar_5"; base = "MicroAsteroids_orias";   pos = "-14406,7971,0";     rot = "0,0,-1,134" },
        @{ id = "micro_sar_6"; base = "MicroAsteroids_kicsi";   pos = "91864,10621,0";     rot = "0.4,0,-0.9,167" },
        @{ id = "micro_sar_7"; base = "MicroAsteroids_nagy";    pos = "-11010,8308,-1119"; rot = "0.2,-1,-0.1,159" },
        @{ id = "micro_sar_8"; base = "MicroAsteroids_nagy";    pos = "90634,12015,18";    rot = "0,0,-1,73" }
    )
    jumpNodes = @(
        @{ id = "sarnath_to_ikur";   otherNode = "ikur_to_sarnath";   pos = "-25000,-35000,2000";  name = "Sarnath >> Ikur" },
        @{ id = "sarnath_to_volkov"; otherNode = "volkov_to_sarnath"; pos = "55000,-30000,-2500"; name = "Sarnath >> Volkov" },
        @{ id = "sarnath_to_basten"; otherNode = "basten_to_sarnath"; pos = "-30000,55000,1000";   name = "Sarnath >> Basten" }
    )
    ambientE = @()
    asteroids = @(
        @{ id = "ast_sar_1"; base = "Asteroida1"; pos = "63029,83825,693"; rot = "0,0,0,0";         scale = "2.11,3.16,1.58";  rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_sar_2"; base = "Asteroida3"; pos = "66086,88633,0";   rot = "-0.3,0.8,-0.5,45"; scale = "3.03,4.85,6.06";  rotSpeed = "4"; rotAxis = "0,-1,1.5" },
        @{ id = "ast_sar_3"; base = "Asteroida2"; pos = "58945,90989,-642"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";   rotSpeed = "3"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_sar_4"; base = "Asteroida4"; pos = "59337,87336,24";   rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78";  rotSpeed = "6"; rotAxis = "0,-0.5,1" },
        @{ id = "z_ast_sar_1"; base = "Asteroida2"; pos = "-60000,-10000,500";  rot = "0,0,0,0";       scale = "3.4,2.98,3.83"; rotSpeed = "3"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_ast_sar_2"; base = "Asteroida3"; pos = "-55000,-15000,-300"; rot = "-0.3,0.8,-0.5,45"; scale = "3.03,4.85,6.06"; rotSpeed = "4"; rotAxis = "0,-1,1.5"; abs = 1 }
    )
    mineables = @(
        @{ id = "mine_sar_1"; base = "MineableAsteroid1"; capacity = 10032; pos = "-12342,-9981,-78"; rot = "0,0,-1,85"; scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_sar_2"; base = "MineableAsteroid3"; capacity = 8278;  pos = "-21000,-9000,1200";  rot = "0,0,0,0";   scale = "0.25,0.32,0.3";  rotSpeed = "5"; rotAxis = "0.7,0.5,0" },
        @{ id = "mine_sar_3"; base = "MineableAsteroid2"; capacity = 6980;  pos = "62617,89684,1431";  rot = "0,0,0,0";   scale = "0.33,0.29,0.21"; rotSpeed = "4"; rotAxis = "-1,0.5,0" },
        @{ id = "mine_sar_4"; base = "MineableAsteroid4"; capacity = 9375;  pos = "-14836,4826,-747";  rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "z_mine_sar_1"; base = "MineableAsteroid2"; capacity = 9000;  pos = "-58000,-8000,0";   rot = "0,0,-1,85";  scale = "0.21,0.25,0.18"; rotSpeed = "2"; rotAxis = "0,-0.5,-1"; abs = 1 },
        @{ id = "z_hot_sar_1";  base = "MineableAsteroid3"; capacity = 12000; pos = "39000,28000,0";   rot = "0,0,0,0";    scale = "0.25,0.32,0.3";  rotSpeed = "5"; rotAxis = "0.7,0.5,0"; abs = 1 }
    )
    planets = @(
        @{ id = "sarnath_home"; name = "Sarnath Prime"; type = "Terran";    model = "T1"; race = "Human";  owner = "Empire1"; pop = 3000; pos = "43460,-11574,-732"; diameter = 1850;  rot = "1,0,0,4";   rotSpeed = "1.5"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "sarnath_col";  name = "Sarnath Minor"; type = "Plains";    model = "T2"; race = "Human";  owner = "Empire1"; pop = 800;  pos = "-1428,14978,-633";  diameter = 2000;  rot = "-1,0,0,2";  rotSpeed = "1.4"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "tharys";       name = "Tharys";        type = "Desert";    model = "T3"; race = "kariak"; pos = "44183,48500,735";   diameter = 2250;  rot = "-1,0,0,8";  rotSpeed = "3";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "vellen";       name = "Vellen";        type = "Ocean";     model = "T2"; race = "NONE";   pos = "62495,8865,777";    diameter = 3050;  rot = "0,-1,0,5";  rotSpeed = "1";   rotAxis = "0,0,1"; moons = @(
            @{ id = "vellen_m1"; name = "Vellen I"; type = "Lifeless"; model = "T5"; race = "NONE"; pos = "68409,7039,178"; diameter = 1400; rot = "0,0,0,0"; rotSpeed = "1.4"; rotAxis = "0,0,1" }
        ) },
        @{ id = "morthal";      name = "Morthal";       type = "gas_giant"; model = "T4"; race = "NONE";   pos = "486,-47919,0";      diameter = 10500; rot = "0,1,0,9";   rotSpeed = "0.5"; rotAxis = "0,0,1"; moons = @(
            @{ id = "morthal_m1"; name = "Morthal I";  type = "Gaia";   model = "T1"; race = "Human"; pos = "5401,-57245,318";  diameter = 850;  rot = "0,0,0,0"; rotSpeed = "3.7"; rotAxis = "0,0,-1"; orbitroll = 10 },
            @{ id = "morthal_m2"; name = "Morthal II"; type = "Rocky";  model = "T5"; race = "NONE";  pos = "11999,-44647,999"; diameter = 1000; rot = "0,0,0,0"; rotSpeed = "4";   rotAxis = "0,0,1" }
        ) },
        @{ id = "drask";        name = "Drask";         type = "Volcanic";  model = "T3"; race = "NONE";   pos = "-17844,60340,0";    diameter = 1850;  rot = "0,0,0,0";   rotSpeed = "2.2"; rotAxis = "0,0,1"; moons = @() }
    )
    wrecks = @(
        @{ id = "wreck_sar_1"; base = "Wreck2";       money = 5367; pos = "64885,88068,0"; rot = "0,0,0,0"; rotSpeed = "3";  rotAxis = "0,0.5,-1" },
        @{ id = "wreck_sar_2"; base = "Wreck_human";  money = 5733; pos = "62240,83932,135"; rot = "0,0,0,0"; rotSpeed = "3"; rotAxis = "0,0.2,1" },
        @{ id = "z_wreck_sar_1"; base = "Wreck1";     money = 4500; pos = "-61000,-12000,200"; rot = "-0.5,-0.7,0.4,17"; rotSpeed = "5"; rotAxis = "1,1,0"; abs = 1 },
        @{ id = "z_hot_sar_2";   base = "Wreck2";     money = 8000; pos = "31000,21000,0"; rot = "0,0,0,0"; rotSpeed = "3"; rotAxis = "0,0.5,-1"; abs = 1 }
    )
}

$sysMid1 = @{
    systemName = "Ikur"; sun = "Ikur"; sunBase = "RedSun_big"; sunScale = "1,1,1"
    sunPos = "-35000,25000,0"
    scale = 0.7
    ambient = "110,80,60"; background = "Background8"
    lightDiffuse = "255,190,150"; lightSpecular = "240,160,160"
    micros = @(
        @{ id = "micro_iku_1";  base = "MicroAsteroids_nagy";    pos = "-14406,7971,0";     rot = "0,0,-1,134" },
        @{ id = "micro_iku_2";  base = "MicroAsteroids_nagy";    pos = "-13400,3524,0";     rot = "0,0,0,0" },
        @{ id = "micro_iku_3";  base = "MicroAsteroids_kozepes"; pos = "-8997,10845,0";     rot = "0.9,-0.2,0.3,235" },
        @{ id = "micro_iku_4";  base = "MicroAsteroids_nagy";    pos = "94809,15765,0";     rot = "0,0,-1,155" },
        @{ id = "micro_iku_5";  base = "MicroAsteroids_orias";   pos = "94588,11740,-753";  rot = "0,0,-1,63" },
        @{ id = "micro_iku_6";  base = "MicroAsteroids_nagy";    pos = "87443,10266,-222";  rot = "-1,0,0,105" },
        @{ id = "micro_iku_7";  base = "MicroAsteroids_kozepes"; pos = "-18000,9000,0";   rot = "0.2,-0.2,-1,114" },
        @{ id = "micro_iku_8";  base = "MicroAsteroids_kicsi";   pos = "90634,12015,18";    rot = "0,0,-1,73" },
        @{ id = "micro_iku_9";  base = "MicroAsteroids_nagy";    pos = "94164,12916,-1731"; rot = "0,0,-1,63" },
        @{ id = "micro_iku_10"; base = "MicroAsteroids_orias";   pos = "-12000,-20000,0";     rot = "0.2,-0.3,-0.9,57" },
        @{ id = "micro_iku_11"; base = "MicroAsteroids_kozepes"; pos = "87255,14272,0";     rot = "-0.4,-0.4,-0.8,80" },
        @{ id = "micro_iku_12"; base = "MicroAsteroids_nagy";    pos = "-12000,16000,0";      rot = "0,0,-1,87" }
    )
    jumpNodes = @(
        @{ id = "ikur_to_sarnath"; otherNode = "sarnath_to_ikur";   pos = "20000,50000,0";     name = "Ikur >> Sarnath" },
        @{ id = "ikur_to_volkov";  otherNode = "volkov_to_ikur";    pos = "30000,-25000,3000"; name = "Ikur >> Volkov" },
        @{ id = "ikur_to_keshara"; otherNode = "keshara_to_ikur";   pos = "-45000,-40000,-2000"; name = "Ikur >> Keshara" },
        @{ id = "ikur_to_basten";  otherNode = "basten_to_ikur";    pos = "-8000,30000,1500";  name = "Ikur >> Basten" }
    )
    ambientE = @(
        @{ id = "cloud_iku_1"; base = "Cloud1";   pos = "65627,5377,201";   rot = "-0.7,0.7,0.1,20"; scale = "1,1,1" },
        @{ id = "neb_iku_1";   base = "Nebulae";  pos = "74709,41608,-1422"; rot = "-0.3,-0.9,-0.2,16"; scale = "1,1,1" }
    )
    asteroids = @(
        @{ id = "ast_iku_1"; base = "Asteroida1"; pos = "58945,90989,-642"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";   rotSpeed = "3"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_iku_2"; base = "Asteroida3"; pos = "60468,96329,396";  rot = "0,0,0,0";         scale = "5.88,3.53,4.71";  rotSpeed = "2"; rotAxis = "0,-1,1.5" },
        @{ id = "ast_iku_3"; base = "Asteroida1"; pos = "59337,87336,24";   rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78";  rotSpeed = "6"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_iku_4"; base = "Asteroida2"; pos = "63029,83825,693";  rot = "0,0,0,0";         scale = "2.11,3.16,1.58";  rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_iku_5"; base = "Asteroida4"; pos = "66086,88633,0";    rot = "-0.3,0.8,-0.5,45"; scale = "3.03,4.85,6.06";  rotSpeed = "4"; rotAxis = "0,-1,1.5" },
        @{ id = "z_ast_iku_1"; base = "Asteroida1"; pos = "40000,15000,300";  rot = "0,0,0,0";         scale = "2.11,3.16,1.58"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_ast_iku_2"; base = "Asteroida3"; pos = "46000,20000,-200"; rot = "-0.3,0.8,-0.5,45"; scale = "3.03,4.85,6.06"; rotSpeed = "4"; rotAxis = "0,-1,1.5"; abs = 1 }
    )
    mineables = @(
        @{ id = "mine_iku_1"; base = "MineableAsteroid2"; capacity = 11241; pos = "-4602,-13831,-777"; rot = "-0.4,-0.6,-0.7,138"; scale = "0.21,0.25,0.18"; rotSpeed = "2"; rotAxis = "0,-0.5,-1" },
        @{ id = "mine_iku_2"; base = "MineableAsteroid4"; capacity = 9375;  pos = "-14836,4826,-747";  rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_iku_3"; base = "MineableAsteroid1"; capacity = 11252; pos = "93663,13254,1044";  rot = "0,0,-1,2";          scale = "0.22,0.19,0.25"; rotSpeed = "5"; rotAxis = "0,-1,-0.5" },
        @{ id = "mine_iku_4"; base = "MineableAsteroid3"; capacity = 10457; pos = "-7802,8463,1035";   rot = "0.2,-0.9,-0.3,210"; scale = "0.25,0.33,0.29"; rotSpeed = "5"; rotAxis = "0.7,0.5,0" },
        @{ id = "mine_iku_5"; base = "MineableAsteroid2"; capacity = 8215;  pos = "85994,11456,-195";  rot = "-0.6,-0.7,0.3,53";  scale = "0.25,0.35,0.25"; rotSpeed = "6"; rotAxis = "1,0,0" },
        @{ id = "mine_iku_6"; base = "MineableAsteroid1"; capacity = 10032; pos = "-12342,-9981,-78";  rot = "0,0,-1,85";         scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "z_mine_iku_1"; base = "MineableAsteroid4"; capacity = 10000; pos = "43000,18000,0";  rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_hot_iku_1";  base = "MineableAsteroid1"; capacity = 11500; pos = "-31000,21000,0"; rot = "0,0,-1,85";         scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_hot_iku_2";  base = "MineableAsteroid2"; capacity = 9500;  pos = "-39000,29000,0"; rot = "-0.4,-0.6,-0.7,138"; scale = "0.21,0.25,0.18"; rotSpeed = "2"; rotAxis = "0,-0.5,-1"; abs = 1 }
    )
    planets = @(
        @{ id = "ikur_acid";  name = "Ikur'thal"; type = "Acid";      model = "T2"; race = "darzok"; pos = "43460,-11574,-732"; diameter = 1850;  rot = "1,0,0,4";   rotSpeed = "4";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "ikur_des";   name = "Ikur'desh"; type = "Desert";    model = "T2"; race = "kariak"; pos = "44183,48500,735";   diameter = 2250;  rot = "-1,0,0,8";  rotSpeed = "3";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "ikur_rock";  name = "Ikurrok";    type = "Rocky";     model = "T3"; race = "NONE";   pos = "62495,8865,777";    diameter = 2550;  rot = "0,-1,0,5";  rotSpeed = "2";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "ikur_gg";    name = "Ikurvand";   type = "gas_giant"; model = "T4"; race = "NONE";   pos = "486,-47919,0";      diameter = 10500; rot = "0,1,0,9";   rotSpeed = "0.8"; rotAxis = "0,0,1"; moons = @(
            @{ id = "ikur_gg_m1"; name = "Ikurvand I";  type = "Lifeless"; model = "T3"; race = "darzok"; pos = "73975,-37597,0";   diameter = 1850; rot = "0,0,0,0"; rotSpeed = "3.2"; rotAxis = "0,0,1"; orbitroll = 5 },
            @{ id = "ikur_gg_m2"; name = "Ikurvand II"; type = "Volcanic"; model = "T1"; race = "kariak"; pos = "84406,-23749,-1779"; diameter = 950; rot = "0,0,0,0"; rotSpeed = "2.2"; rotAxis = "0,0,1" }
        ) },
        @{ id = "ikur_ice";   name = "Ikurqat";    type = "Arctic";    model = "T2"; race = "NONE";   pos = "-17844,60340,0";    diameter = 2550;  rot = "0,0,0,0";   rotSpeed = "2";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "ikur_plain"; name = "Ikurmezo";   type = "Plains";    model = "T1"; race = "NONE";   pos = "19003,-43823,-678"; diameter = 2000;  rot = "0,0,0,0";   rotSpeed = "1.5"; rotAxis = "0,0,1"; moons = @() }
    )
    wrecks = @(
        @{ id = "wreck_iku_1"; base = "Wreck3";       money = 9628; pos = "91044,18009,558"; rot = "0,0,0,0"; rotSpeed = "8";  rotAxis = "0,-0.5,1" },
        @{ id = "wreck_iku_2"; base = "Wreck1";       money = 4720; pos = "67614,47402,-141"; rot = "-0.5,-0.7,0.4,17"; rotSpeed = "5"; rotAxis = "1,1,0" },
        @{ id = "wreck_iku_3"; base = "Wreck_kariak"; money = 6192; pos = "94666,10132,327"; rot = "-0.6,-0.7,-0.4,23"; rotSpeed = "5"; rotAxis = "1,1,0" },
        @{ id = "z_wreck_iku_1"; base = "Wreck3";     money = 7000; pos = "38000,22000,100"; rot = "0,0,0,0"; rotSpeed = "8"; rotAxis = "0,-0.5,1"; abs = 1 }
    )
}

$sysHome2 = @{
    systemName = "Volkov"; sun = "Volkov"; sunBase = "Sun"; sunScale = "0.45,0.45,0.45"
    sunPos = "20000,-30000,0"
    scale = 0.65
    ambient = "90,95,110"; background = "Background9"
    lightDiffuse = "240,240,255"; lightSpecular = "220,220,245"
    micros = @(
        @{ id = "micro_vol_1"; base = "MicroAsteroids_nagy";    pos = "-12000,16000,0";      rot = "0,0,-1,87" },
        @{ id = "micro_vol_2"; base = "MicroAsteroids_nagy";    pos = "-11010,8308,-1119"; rot = "0.2,-1,-0.1,159" },
        @{ id = "micro_vol_3"; base = "MicroAsteroids_kozepes"; pos = "94809,15765,0";     rot = "0,0,-1,155" },
        @{ id = "micro_vol_4"; base = "MicroAsteroids_nagy";    pos = "-13400,3524,0";     rot = "0,0,0,0" },
        @{ id = "micro_vol_5"; base = "MicroAsteroids_orias";   pos = "-14406,7971,0";     rot = "0,0,-1,134" },
        @{ id = "micro_vol_6"; base = "MicroAsteroids_nagy";    pos = "94164,12916,-1731"; rot = "0,0,-1,63" },
        @{ id = "micro_vol_7"; base = "MicroAsteroids_kozepes"; pos = "-8997,10845,0";     rot = "0.9,-0.2,0.3,235" },
        @{ id = "micro_vol_8"; base = "MicroAsteroids_kicsi";   pos = "87255,14272,0";     rot = "-0.4,-0.4,-0.8,80" },
        @{ id = "micro_vol_9"; base = "MicroAsteroids_nagy";    pos = "91864,10621,0";     rot = "0.4,0,-0.9,167" }
    )
    jumpNodes = @(
        @{ id = "volkov_to_ikur";    otherNode = "ikur_to_volkov";    pos = "-40000,-5000,0";    name = "Volkov >> Ikur" },
        @{ id = "volkov_to_keshara"; otherNode = "keshara_to_volkov"; pos = "45000,-55000,-2000"; name = "Volkov >> Keshara" },
        @{ id = "volkov_to_sarnath"; otherNode = "sarnath_to_volkov"; pos = "-5000,-70000,1000"; name = "Volkov >> Sarnath" }
    )
    ambientE = @(
        @{ id = "neb_vol_1"; base = "Nebulae"; pos = "65627,5377,201"; rot = "0.3,-0.9,-0.2,16"; scale = "1,1,1" }
    )
    asteroids = @(
        @{ id = "ast_vol_1"; base = "Asteroida1"; pos = "58945,90989,-642"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";  rotSpeed = "3"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_vol_2"; base = "Asteroida3"; pos = "60468,96329,396";  rot = "0,0,0,0";         scale = "5.88,3.53,4.71"; rotSpeed = "2"; rotAxis = "0,-1,1.5" },
        @{ id = "ast_vol_3"; base = "Asteroida2"; pos = "63029,83825,693";  rot = "0,0,0,0";         scale = "2.11,3.16,1.58"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_vol_4"; base = "Asteroida4"; pos = "59337,87336,24";   rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78"; rotSpeed = "6"; rotAxis = "0,-0.5,1" },
        @{ id = "z_ast_vol_1"; base = "Asteroida1"; pos = "55000,-10000,400";  rot = "0,0,0,0";       scale = "2.11,3.16,1.58"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_ast_vol_2"; base = "Asteroida4"; pos = "60000,-15000,-300"; rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78"; rotSpeed = "6"; rotAxis = "0,-0.5,1"; abs = 1 }
    )
    mineables = @(
        @{ id = "mine_vol_1"; base = "MineableAsteroid1"; capacity = 10032; pos = "-12342,-9981,-78"; rot = "0,0,-1,85"; scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_vol_2"; base = "MineableAsteroid3"; capacity = 8278;  pos = "-21000,-9000,1200";  rot = "0,0,0,0";   scale = "0.25,0.32,0.3";  rotSpeed = "5"; rotAxis = "0.7,0.5,0" },
        @{ id = "mine_vol_3"; base = "MineableAsteroid2"; capacity = 6980;  pos = "62617,89684,1431";  rot = "0,0,0,0";   scale = "0.33,0.29,0.21"; rotSpeed = "4"; rotAxis = "-1,0.5,0" },
        @{ id = "mine_vol_4"; base = "MineableAsteroid4"; capacity = 9375;  pos = "-14836,4826,-747";  rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_vol_5"; base = "MineableAsteroid2"; capacity = 11241; pos = "-4602,-13831,-777"; rot = "-0.4,-0.6,-0.7,138"; scale = "0.21,0.25,0.18"; rotSpeed = "2"; rotAxis = "0,-0.5,-1" },
        @{ id = "z_mine_vol_1"; base = "MineableAsteroid1"; capacity = 10500; pos = "58000,-12000,0"; rot = "0,0,-1,85"; scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_hot_vol_1";  base = "MineableAsteroid3"; capacity = 11000; pos = "24000,-33000,0"; rot = "0,0,0,0"; scale = "0.25,0.32,0.3"; rotSpeed = "5"; rotAxis = "0.7,0.5,0"; abs = 1 }
    )
    planets = @(
        @{ id = "volkov_home"; name = "Volkov Prime"; type = "Terran"; model = "T2"; race = "Human";  owner = "Empire2"; pop = 3000; pos = "43460,-11574,-732"; diameter = 1850; rot = "1,0,0,4";  rotSpeed = "1.5"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "volkov_col";  name = "Volkovoerd";  type = "Forest"; model = "T1"; race = "Human";  owner = "Empire2"; pop = 800;  pos = "19003,-43823,-678"; diameter = 2000; rot = "0,0,0,0";  rotSpeed = "1.5"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "volkov_arc";  name = "Volkovar";    type = "Arctic"; model = "T2"; race = "NONE";  pos = "-1428,14978,-633";  diameter = 2570; rot = "-1,0,0,2"; rotSpeed = "1.4"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "volkov_oce";  name = "Volkosea";    type = "Ocean";  model = "T2"; race = "NONE";  pos = "62495,8865,777";   diameter = 3050; rot = "0,-1,0,5"; rotSpeed = "1.6"; rotAxis = "0,0,1"; moons = @(
            @{ id = "volkov_oce_m1"; name = "Volkosea I"; type = "Gaia"; model = "T1"; race = "Human"; pos = "68409,7039,178"; diameter = 850; rot = "0,0,0,0"; rotSpeed = "1.9"; rotAxis = "0,0,1" }
        ) },
        @{ id = "volkov_gg";   name = "Volkgoth";    type = "gas_giant"; model = "T4"; race = "NONE"; pos = "486,-47919,0";     diameter = 10500; rot = "0,1,0,9";  rotSpeed = "0.5"; rotAxis = "0,0,1"; moons = @(
            @{ id = "volkov_gg_m1"; name = "Volkgoth I";  type = "Forest"; model = "T1"; race = "NONE";  pos = "-8621,-35191,-1446"; diameter = 1450; rot = "0,0,0,0"; rotSpeed = "2";  rotAxis = "0,0,1"; orbitroll = -5 },
            @{ id = "volkov_gg_m2"; name = "Volkgoth II"; type = "Terran"; model = "T2"; race = "Human"; pos = "-12982,-51975,-2025"; diameter = 1100; rot = "0,0,0,0"; rotSpeed = "2.2"; rotAxis = "0,0,1"; orbitroll = 5 }
        ) },
        @{ id = "volkov_acid"; name = "Volkaarn";    type = "Acid";   model = "T1"; race = "NONE";  pos = "-17844,60340,0";   diameter = 2000; rot = "0,0,0,0";  rotSpeed = "4";   rotAxis = "0,0,1"; moons = @() }
    )
    wrecks = @(
        @{ id = "wreck_vol_1"; base = "Wreck_human";     money = 5733; pos = "62240,83932,135"; rot = "0,0,0,0"; rotSpeed = "3"; rotAxis = "0,0.2,1" },
        @{ id = "wreck_vol_2"; base = "Wreck_napelemmel"; money = 7347; pos = "-14793,5520,2388"; rot = "0,0,0,0"; rotSpeed = "6"; rotAxis = "0.3,-0.5,0.7" },
        @{ id = "z_wreck_vol_1"; base = "Wreck_human";   money = 6000; pos = "52000,-8000,200";  rot = "0,0,0,0"; rotSpeed = "3"; rotAxis = "0,0.2,1"; abs = 1 },
        @{ id = "z_hot_vol_2";   base = "Wreck_kariak";  money = 5500; pos = "16000,-26000,0";   rot = "-0.6,-0.7,-0.4,23"; rotSpeed = "5"; rotAxis = "1,1,0"; abs = 1 }
    )
}

$sysMid2 = @{
    systemName = "Basten"; sun = "Basten"; sunBase = "BlueSun"; sunScale = "1.5,1.5,1.5"
    sunPos = "-30000,-35000,0"
    scale = 0.7
    ambient = "120,70,40"; background = "Background12"
    lightDiffuse = "200,220,255"; lightSpecular = "200,210,240"
    micros = @(
        @{ id = "micro_bas_1";  base = "MicroAsteroids_nagy";    pos = "91864,10621,0";     rot = "0.4,0,-0.9,167" },
        @{ id = "micro_bas_2";  base = "MicroAsteroids_nagy";    pos = "-8997,10845,0";     rot = "0.9,-0.2,0.3,235" },
        @{ id = "micro_bas_3";  base = "MicroAsteroids_kozepes"; pos = "94164,12916,-1731"; rot = "0,0,-1,63" },
        @{ id = "micro_bas_4";  base = "MicroAsteroids_nagy";    pos = "-11010,8308,-1119"; rot = "0.2,-1,-0.1,159" },
        @{ id = "micro_bas_5";  base = "MicroAsteroids_orias";   pos = "-14406,7971,0";     rot = "0,0,-1,134" },
        @{ id = "micro_bas_6";  base = "MicroAsteroids_nagy";    pos = "-13400,3524,0";     rot = "0,0,0,0" },
        @{ id = "micro_bas_7";  base = "MicroAsteroids_kozepes"; pos = "-12000,16000,0";      rot = "0,0,-1,87" },
        @{ id = "micro_bas_8";  base = "MicroAsteroids_nagy";    pos = "94809,15765,0";     rot = "0,0,-1,155" },
        @{ id = "micro_bas_9";  base = "MicroAsteroids_kicsi";   pos = "90634,12015,18";    rot = "0,0,-1,73" },
        @{ id = "micro_bas_10"; base = "MicroAsteroids_nagy";    pos = "94588,11740,-753";  rot = "0,0,-1,63" }
    )
    jumpNodes = @(
        @{ id = "basten_to_keshara"; otherNode = "keshara_to_basten"; pos = "-65000,-20000,2000"; name = "Basten >> Keshara" },
        @{ id = "basten_to_ikur";    otherNode = "ikur_to_basten";    pos = "-50000,20000,-1000"; name = "Basten >> Ikur" },
        @{ id = "basten_to_sarnath"; otherNode = "sarnath_to_basten"; pos = "10000,-60000,0";     name = "Basten >> Sarnath" }
    )
    ambientE = @(
        @{ id = "neb_bas_1";  base = "Nebulae"; pos = "74709,41608,-1422"; rot = "-0.3,-0.9,-0.2,16"; scale = "1,1,1" },
        @{ id = "cloud_bas_1"; base = "Cloud1";  pos = "65627,5377,201";    rot = "-0.7,0.7,0.1,20";  scale = "1,1,1" }
    )
    asteroids = @(
        @{ id = "ast_bas_1"; base = "Asteroida1"; pos = "63029,83825,693"; rot = "0,0,0,0";         scale = "2.11,3.16,1.58";  rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_bas_2"; base = "Asteroida3"; pos = "66086,88633,0";   rot = "-0.3,0.8,-0.5,45"; scale = "3.03,4.85,6.06";  rotSpeed = "4"; rotAxis = "0,-1,1.5" },
        @{ id = "ast_bas_3"; base = "Asteroida1"; pos = "59337,87336,24";  rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78";  rotSpeed = "6"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_bas_4"; base = "Asteroida2"; pos = "58945,90989,-642"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";   rotSpeed = "3"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_bas_5"; base = "Asteroida4"; pos = "60468,96329,396"; rot = "0,0,0,0";         scale = "5.88,3.53,4.71";  rotSpeed = "2"; rotAxis = "0,-1,1.5" },
        @{ id = "z_ast_bas_1"; base = "Asteroida3"; pos = "25000,15000,500"; rot = "-0.3,0.8,-0.5,45"; scale = "3.03,4.85,6.06"; rotSpeed = "4"; rotAxis = "0,-1,1.5"; abs = 1 },
        @{ id = "z_ast_bas_2"; base = "Asteroida2"; pos = "30000,20000,-200"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";  rotSpeed = "3"; rotAxis = "0,-0.5,1"; abs = 1 }
    )
    mineables = @(
        @{ id = "mine_bas_1"; base = "MineableAsteroid2"; capacity = 8215;  pos = "85994,11456,-195";  rot = "-0.6,-0.7,0.3,53";  scale = "0.25,0.35,0.25"; rotSpeed = "6"; rotAxis = "1,0,0" },
        @{ id = "mine_bas_2"; base = "MineableAsteroid3"; capacity = 10457; pos = "-7802,8463,1035";    rot = "0.2,-0.9,-0.3,210"; scale = "0.25,0.33,0.29"; rotSpeed = "5"; rotAxis = "0.7,0.5,0" },
        @{ id = "mine_bas_3"; base = "MineableAsteroid4"; capacity = 9375;  pos = "-14836,4826,-747";   rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_bas_4"; base = "MineableAsteroid1"; capacity = 11241; pos = "-4602,-13831,-777";  rot = "-0.4,-0.6,-0.7,138"; scale = "0.21,0.25,0.18"; rotSpeed = "2"; rotAxis = "0,-0.5,-1" },
        @{ id = "mine_bas_5"; base = "MineableAsteroid1"; capacity = 10032; pos = "-12342,-9981,-78";   rot = "0,0,-1,85";         scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_bas_6"; base = "MineableAsteroid2"; capacity = 6980;  pos = "62617,89684,1431";   rot = "0,0,0,0";           scale = "0.33,0.29,0.21"; rotSpeed = "4"; rotAxis = "-1,0.5,0" },
        @{ id = "z_mine_bas_1"; base = "MineableAsteroid2"; capacity = 10000; pos = "28000,17000,0";  rot = "-0.6,-0.7,0.3,53"; scale = "0.25,0.35,0.25"; rotSpeed = "6"; rotAxis = "1,0,0"; abs = 1 },
        @{ id = "z_mine_bas_2"; base = "MineableAsteroid4"; capacity = 9000;  pos = "22000,20000,100"; rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_hot_bas_1";  base = "MineableAsteroid2"; capacity = 12000; pos = "-26000,-38000,0"; rot = "-0.4,-0.6,-0.7,138"; scale = "0.21,0.25,0.18"; rotSpeed = "2"; rotAxis = "0,-0.5,-1"; abs = 1 },
        @{ id = "z_hot_bas_2";  base = "MineableAsteroid1"; capacity = 10500; pos = "-35000,-32000,0"; rot = "0,0,-1,85";        scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 }
    )
    planets = @(
        @{ id = "basten_vol";  name = "Bastennar";  type = "Volcanic"; model = "T2"; race = "darzok"; pos = "43460,-11574,-732"; diameter = 1850; rot = "1,0,0,4";  rotSpeed = "1";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "basten_rock"; name = "Bastenroc";  type = "Rocky";    model = "T2"; race = "NONE";   pos = "44183,48500,735";   diameter = 2250; rot = "-1,0,0,8"; rotSpeed = "2.5"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "basten_ice";  name = "Bastenfell"; type = "Arctic";   model = "T2"; race = "NONE";   pos = "62495,8865,777";    diameter = 2550; rot = "0,-1,0,5"; rotSpeed = "2";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "basten_gg";   name = "Bastengor";  type = "gas_giant"; model = "T4"; race = "NONE";  pos = "86269,-40948,0";   diameter = 9500; rot = "1,0,0,10"; rotSpeed = "0.8"; rotAxis = "0,0,1"; moons = @(
            @{ id = "basten_gg_m1"; name = "Bastengor I";  type = "Desert"; model = "T2"; race = "kariak"; pos = "83823,-30925,-1020"; diameter = 1050; rot = "0,0,0,0"; rotSpeed = "3";  rotAxis = "0,0,1" },
            @{ id = "basten_gg_m2"; name = "Bastengor II"; type = "Rocky";  model = "T5"; race = "NONE";   pos = "95302,-57150,2499";  diameter = 1000; rot = "0,0,0,0"; rotSpeed = "4";  rotAxis = "0,0,1" }
        ) },
        @{ id = "basten_des"; name = "Bastendar";   type = "Desert";   model = "T2"; race = "kariak"; pos = "-17844,60340,0";    diameter = 1850; rot = "0,0,0,0";  rotSpeed = "3";   rotAxis = "0,0,1"; moons = @() },
        @{ id = "basten_life"; name = "Bastenholt"; type = "Lifeless"; model = "T5"; race = "NONE";   pos = "-1428,14978,-633";  diameter = 2000; rot = "-1,0,0,2"; rotSpeed = "1.4"; rotAxis = "0,0,1"; moons = @() }
    )
    wrecks = @(
        @{ id = "wreck_bas_1"; base = "Wreck_napelemmel"; money = 7347; pos = "-14793,5520,2388"; rot = "0,0,0,0"; rotSpeed = "6"; rotAxis = "0.3,-0.5,0.7" },
        @{ id = "wreck_bas_2"; base = "Wreck3";           money = 6192; pos = "94666,10132,327";  rot = "-0.6,-0.7,-0.4,23"; rotSpeed = "5"; rotAxis = "1,1,0" },
        @{ id = "wreck_bas_3"; base = "Wreck1";           money = 3562; pos = "64022,84409,-468"; rot = "0,0,0,0"; rotSpeed = "12"; rotAxis = "1,0,0" },
        @{ id = "z_wreck_bas_1"; base = "Wreck1";         money = 4800; pos = "33000,15000,-100"; rot = "-0.5,-0.7,0.4,17"; rotSpeed = "5"; rotAxis = "1,1,0"; abs = 1 }
    )
}

$sysHome3 = @{
    systemName = "Keshara"; sun = "Keshara"; sunBase = "RedSun"; sunScale = "1,1,1"
    sunPos = "20000,42000,0"
    scale = 0.55
    ambient = "100,90,75"; background = "Background1"
    lightDiffuse = "255,210,180"; lightSpecular = "240,200,180"
    micros = @(
        @{ id = "micro_kes_1"; base = "MicroAsteroids_nagy";    pos = "87255,14272,0";  rot = "-0.4,-0.4,-0.8,80" },
        @{ id = "micro_kes_2"; base = "MicroAsteroids_nagy";    pos = "90634,12015,18"; rot = "0,0,-1,73" },
        @{ id = "micro_kes_3"; base = "MicroAsteroids_kozepes"; pos = "-12000,-20000,0";  rot = "0.2,-0.3,-0.9,57" },
        @{ id = "micro_kes_4"; base = "MicroAsteroids_nagy";    pos = "94809,15765,0";  rot = "0,0,-1,155" },
        @{ id = "micro_kes_5"; base = "MicroAsteroids_orias";   pos = "94588,11740,-753"; rot = "0,0,-1,63" },
        @{ id = "micro_kes_6"; base = "MicroAsteroids_nagy";    pos = "-12000,16000,0";   rot = "0,0,-1,87" },
        @{ id = "micro_kes_7"; base = "MicroAsteroids_kozepes"; pos = "-11010,8308,-1119"; rot = "0.2,-1,-0.1,159" },
        @{ id = "micro_kes_8"; base = "MicroAsteroids_kicsi";   pos = "-8997,10845,0";  rot = "0.9,-0.2,0.3,235" },
        @{ id = "micro_kes_9"; base = "MicroAsteroids_nagy";    pos = "91864,10621,0";  rot = "0.4,0,-0.9,167" }
    )
    jumpNodes = @(
        @{ id = "keshara_to_basten"; otherNode = "basten_to_keshara"; pos = "65000,25000,0";     name = "Keshara >> Basten" },
        @{ id = "keshara_to_ikur";   otherNode = "ikur_to_keshara";   pos = "-30000,30000,2000"; name = "Keshara >> Ikur" },
        @{ id = "keshara_to_volkov"; otherNode = "volkov_to_keshara"; pos = "50000,-20000,-1500"; name = "Keshara >> Volkov" }
    )
    ambientE = @(
        @{ id = "cloud_kes_1"; base = "Cloud1"; pos = "65627,5377,201"; rot = "-0.7,0.7,0.1,20"; scale = "1,1,1" }
    )
    asteroids = @(
        @{ id = "ast_kes_1"; base = "Asteroida1"; pos = "59337,87336,24";  rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78";  rotSpeed = "6"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_kes_2"; base = "Asteroida3"; pos = "60468,96329,396"; rot = "0,0,0,0";          scale = "5.88,3.53,4.71"; rotSpeed = "2"; rotAxis = "0,-1,1.5" },
        @{ id = "ast_kes_3"; base = "Asteroida2"; pos = "58945,90989,-642"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";  rotSpeed = "3"; rotAxis = "0,-0.5,1" },
        @{ id = "ast_kes_4"; base = "Asteroida4"; pos = "63029,83825,693"; rot = "0,0,0,0";         scale = "2.11,3.16,1.58"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "z_ast_kes_1"; base = "Asteroida1"; pos = "70000,70000,300";  rot = "0,0,0,0";         scale = "2.11,3.16,1.58"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_ast_kes_2"; base = "Asteroida2"; pos = "75000,65000,-200"; rot = "0,0,0,0";         scale = "3.4,2.98,3.83";  rotSpeed = "3"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_ast_kes_3"; base = "Asteroida4"; pos = "-50000,5000,400";  rot = "-0.1,-0.8,-0.5,50"; scale = "5.56,1.67,2.78"; rotSpeed = "6"; rotAxis = "0,-0.5,1"; abs = 1 }
    )
    mineables = @(
        @{ id = "mine_kes_1"; base = "MineableAsteroid1"; capacity = 10032; pos = "-12342,-9981,-78"; rot = "0,0,-1,85"; scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_kes_2"; base = "MineableAsteroid3"; capacity = 8278;  pos = "-21000,-9000,1200";  rot = "0,0,0,0";   scale = "0.25,0.32,0.3";  rotSpeed = "5"; rotAxis = "0.7,0.5,0" },
        @{ id = "mine_kes_3"; base = "MineableAsteroid2"; capacity = 6980;  pos = "62617,89684,1431";  rot = "0,0,0,0";   scale = "0.33,0.29,0.21"; rotSpeed = "4"; rotAxis = "-1,0.5,0" },
        @{ id = "mine_kes_4"; base = "MineableAsteroid4"; capacity = 9375;  pos = "-14836,4826,-747";  rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1" },
        @{ id = "mine_kes_5"; base = "MineableAsteroid2"; capacity = 10457; pos = "-7802,8463,1035";   rot = "0.2,-0.9,-0.3,210"; scale = "0.25,0.33,0.29"; rotSpeed = "5"; rotAxis = "0.7,0.5,0" },
        @{ id = "z_mine_kes_1"; base = "MineableAsteroid1"; capacity = 10000; pos = "72000,68000,0";  rot = "0,0,-1,85"; scale = "0.25,0.29,0.23"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_mine_kes_2"; base = "MineableAsteroid2"; capacity = 9000;  pos = "-55000,8000,0";   rot = "-0.6,-0.7,0.3,53"; scale = "0.25,0.35,0.25"; rotSpeed = "6"; rotAxis = "1,0,0"; abs = 1 },
        @{ id = "z_hot_kes_1";  base = "MineableAsteroid3"; capacity = 11500; pos = "24000,45000,0";  rot = "0,0,0,0";   scale = "0.25,0.32,0.3";  rotSpeed = "5"; rotAxis = "0.7,0.5,0"; abs = 1 },
        @{ id = "z_hot_kes_2";  base = "MineableAsteroid4"; capacity = 9500;  pos = "16000,38000,0";  rot = "-0.4,-0.6,-0.6,110"; scale = "0.24,0.28,0.32"; rotSpeed = "2"; rotAxis = "0,-0.5,1"; abs = 1 }
    )
    planets = @(
        @{ id = "keshara_home"; name = "Keshara Prime"; type = "Terran"; model = "T1"; race = "Human";  owner = "Empire3"; pop = 3000; pos = "43460,-11574,-732"; diameter = 1850; rot = "1,0,0,4";  rotSpeed = "1.5"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "keshara_col";  name = "Kesharran";     type = "Desert"; model = "T2"; race = "Human";  owner = "Empire3"; pop = 800;  pos = "44183,48500,735";   diameter = 2250; rot = "-1,0,0,8"; rotSpeed = "2.2"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "keshara_for";  name = "Kesharin";      type = "Forest"; model = "T1"; race = "NONE";  pos = "19003,-43823,-678"; diameter = 2000; rot = "0,0,0,0";  rotSpeed = "1.5"; rotAxis = "0,0,1"; moons = @() },
        @{ id = "keshara_oce";  name = "Keshocean";     type = "Ocean";  model = "T2"; race = "NONE";  pos = "62495,8865,777";   diameter = 3050; rot = "0,-1,0,5"; rotSpeed = "1.6"; rotAxis = "0,0,1"; moons = @(
            @{ id = "keshara_oce_m1"; name = "Keshocean I"; type = "Terran"; model = "T2"; race = "Human"; pos = "33550,17890,-177"; diameter = 1500; rot = "0,0,0,0"; rotSpeed = "1.4"; rotAxis = "0,0,1"; orbitroll = -10 }
        ) },
        @{ id = "keshara_gg";   name = "Keshavar";      type = "gas_giant"; model = "T4"; race = "NONE"; pos = "86269,-40948,0";   diameter = 9500; rot = "1,0,0,10"; rotSpeed = "0.8"; rotAxis = "0,0,1"; moons = @(
            @{ id = "keshara_gg_m1"; name = "Keshavar I";  type = "Rocky";    model = "T5"; race = "NONE";   pos = "95302,-57150,2499";  diameter = 1000; rot = "0,0,0,0"; rotSpeed = "4";  rotAxis = "0,0,1" },
            @{ id = "keshara_gg_m2"; name = "Keshavar II"; type = "Volcanic"; model = "T1"; race = "kariak"; pos = "84406,-23749,-1779"; diameter = 950; rot = "0,0,0,0"; rotSpeed = "2.2"; rotAxis = "0,0,1" }
        ) },
        @{ id = "keshara_arc"; name = "Keshafagy";      type = "Arctic";  model = "T1"; race = "NONE";  pos = "-17844,60340,0";   diameter = 2570; rot = "0,0,0,0";  rotSpeed = "1.4"; rotAxis = "0,0,1"; moons = @() }
    )
    wrecks = @(
        @{ id = "wreck_kes_1"; base = "Wreck3";      money = 5367; pos = "64885,88068,0"; rot = "0,0,0,0"; rotSpeed = "3"; rotAxis = "0,0.5,-1" },
        @{ id = "wreck_kes_2"; base = "Wreck2";      money = 3562; pos = "64022,84409,-468"; rot = "0,0,0,0"; rotSpeed = "12"; rotAxis = "1,0,0" },
        @{ id = "z_wreck_kes_1"; base = "Wreck3";    money = 6500; pos = "68000,72000,100"; rot = "0,0,0,0"; rotSpeed = "8"; rotAxis = "0,-0.5,1"; abs = 1 },
        @{ id = "z_wreck_kes_2"; base = "Wreck2";    money = 5000; pos = "-60000,3000,-100"; rot = "0,0,0,0"; rotSpeed = "3"; rotAxis = "0,0.5,-1"; abs = 1 }
    )
}

# rings near the gas giants
$sysHome1.ambientE += @(
    @{ id = "ring_sar_1"; base = "Ring_viola"; pos = "486,-47919,300"; rot = "0.9,0.4,0,6"; scale = "40,40,40" }
)
$sysMid1.ambientE += @(
    @{ id = "ring_iku_1"; base = "Ring_blue"; pos = "486,-47919,500"; rot = "1,-0.1,-0.1,172"; scale = "38,38,38" }
)
$sysHome2.ambientE += @(
    @{ id = "ring_vol_1"; base = "SaturnRing"; pos = "486,-47919,-200"; rot = "1,-0.2,0,161"; scale = "42,42,42" }
)
$sysMid2.ambientE += @(
    @{ id = "ring_bas_1"; base = "Ring_viola"; pos = "86269,-40948,300"; rot = "0.9,0.4,0,6"; scale = "30,30,30" }
)
$sysHome3.ambientE += @(
    @{ id = "ring_kes_1"; base = "Ring_blue"; pos = "86269,-40948,400"; rot = "1,-0.1,-0.1,172"; scale = "32,32,32" }
)

# ---------------------------------------------------------------------------
# Assemble the file
# ---------------------------------------------------------------------------
Out 0 "MultiPlayerName=$MapName"
Out 0 "MultiPlayerDesc=`"#iMULTIDESC_NOVA#`""
Out 0 "PlayerEmpireName=Empire1,Empire2,Empire3"
Out 0 "Skirmish=1"
Out 0 "Script=$($MapName.ToLower()).scp"
Out 0 "NextLevelName=`"`""
Out 0 "WinAutomaticly=1"
Out 0 "LevelNr=100"
Out 0 "TransferNeededToSave=0"
Out 0 "TransferNeededToSelect=0"
Out 0 "TransferSquadsNr=0"
Out 0 "TransferHeroesNr=0"
Out 0 "PlayerSolarSystem=`"`""
Out 0 "PlayerStartPos=0,0,0"

foreach ($l in $planetTypesBlock) { $sb.Add($l) }
foreach ($l in $racesBlock)       { $sb.Add($l) }

Out 0 "[Inventions]"
Out 0 "{"
Out 0 "}"

Out 0 "[Solar systems]"
Out 0 "{"
Out 1 "Version=2"
Out 1 "Version=2"

Emit-System $sysHome1
Emit-System $sysMid1
Emit-System $sysHome2
Emit-System $sysMid2
Emit-System $sysHome3

# HyperSpace
Out 1 "[HyperSpace]"
Out 1 "{"
Out 2 "Base=SolarSystem"
Out 2 "Real=0"
Emit-NameBlock 2 "HyperSpace"
Out 2 "[Entities]"
Out 2 "{"
Out 3 "[background]"
Out 3 "{"
Out 4 "Base=HyperSpaceBack"
Out 4 "Owner=NONE"
Out 4 "Race=NONE"
Out 4 "Pos=-19754,-10469,6341"
Out 4 "Rot=0,0,0,0"
Out 4 "Scale=1,1,1"
Out 3 "}"
Out 2 "}"
Out 1 "}"
Out 0 "}"

# ---------------------------------------------------------------------------
# Empires: 3 player empires (FFA) + engine empires (copied from stock)
# ---------------------------------------------------------------------------
function Emit-PlayerEmpire([string]$id, [int]$teamNr, [string]$color, [string]$researchList, [string]$nameKey) {
    $logo = $id.Replace("Empire", "")
    Out 1 "[$id]"
    Out 1 "{"
    Out 2 "Base=Empire"
    Out 2 "Logo=gfx\\interface\\Ikonok\\Multiplayer$logo\\multiplayer_ikon.tga"
    Out 2 "LogoMdl=gfx/interface/Ikonok/Multiplayer$logo/Multiplayer.bmod"
    Out 2 "MaxFuel=2"
    Out 2 "Color=$color"
    Out 2 "Flare=`"`""
    Out 2 "IsRealEmpire=1"
    Out 2 "IsRealEmpireOrIndependent=1"
    Out 2 "Team=Team$teamNr"
    Out 2 "Money=500"
    Out 2 "Race=SELECTABLE"
    Out 2 "MaxShipGroupNr=8"
    Out 2 "MaxSpyGroupNr=3"
    Out 2 "MaxSpecialGroupNr=4"
    Out 2 "CompletedResearchPoints=0"
    Out 2 "ResearchList=Game_inf/ResearchLists/$researchList"
    Out 2 "AIMode=Occupancy"
    Emit-NameBlock 2 $nameKey
    Out 2 "[Invention states]"
    Out 2 "{"
    Out 2 "}"
    Out 1 "}"
}

Out 0 "[Empires]"
Out 0 "{"

Out 1 "[NONE]"
Out 1 "{"
Out 2 "Race=NONE"
Out 2 "Base=Empire"
Out 2 "Logo=gfx\\interface\\Ikonok\\Independent\\semleges_ikon.tga"
Out 2 "LogoMdl=gfx/interface/Ikonok/Independent/semleges.bmod"
Out 2 "MaxFuel=2"
Out 2 "Color=128,128,128"
Out 2 "Flare=`"`""
Out 2 "IsRealEmpire=0"
Out 2 "IsRealEmpireOrIndependent=0"
Out 2 "Money=0"
Out 2 "[Invention states]"
Out 2 "{"
Out 2 "}"
Out 1 "}"

Emit-PlayerEmpire "Empire1" 1 "246,0,0"    "HumanStandard.inf"  "#iNEW_EMPIRE08#"
Emit-PlayerEmpire "Empire2" 2 "64,211,64"  "DarzokStandard.inf" "#iNEW_EMPIRE09#"
Emit-PlayerEmpire "Empire3" 3 "74,74,255"  "KariakStandard.inf" "#iNEW_EMPIRE10#"

Out 1 "[Alien]"
Out 1 "{"
Out 2 "Race=DARZOK"
Out 2 "Base=Empire"
Out 2 "Logo=gfx\\interface\\Ikonok\\Alien\\alien_ikon.tga"
Out 2 "LogoMdl=gfx/interface/Ikonok/Alien/Alien.bmod"
Out 2 "MaxFuel=2"
Out 2 "Color=228,0,188"
Out 2 "Flare=`"`""
Out 2 "CanSeeInfo=0"
Out 2 "IsRealEmpire=0"
Out 2 "IsRealEmpireOrIndependent=1"
Out 2 "Money=1000000"
Out 2 "SeenOnEmpireInfoScreen=0"
Emit-NameBlock 2 "Alien empire"
Out 2 "[Invention states]"
Out 2 "{"
Out 3 "sh_bas21=5"
Out 3 "wmi_bas07=5"
Out 2 "}"
Out 1 "}"

Out 1 "[rndattackers]"
Out 1 "{"
Out 2 "Race=HUMAN"
Out 2 "Base=Empire"
Out 2 "Logo=gfx\\interface\\Ikonok\\Independent\\semleges_ikon.tga"
Out 2 "LogoMdl=gfx/interface/Ikonok/Independent/semleges.bmod"
Out 2 "MaxFuel=2"
Out 2 "Color=220,210,210"
Out 2 "Flare=`"`""
Out 2 "IsRealEmpire=1"
Out 2 "IsRealEmpireOrIndependent=1"
Out 2 "IsRandomEmpire=1"
Out 2 "Money=200000"
Out 2 "SeenOnEmpireInfoScreen=0"
Emit-NameBlock 2 "#iNEW_EMPIRE18#"
Out 2 "[AISettings]"
Out 2 "{"
Out 3 "ResearchPoints=0"
Out 3 "ResearchList=Game_inf/ResearchLists/HumanOccupancy.inf"
Out 3 "[WaitTimeBeforeFirstAttack]"
Out 3 "{"
Out 4 "Easy=100"
Out 4 "Medium=50"
Out 4 "Difficult=5"
Out 3 "}"
Out 2 "}"
Out 2 "[Invention states]"
Out 2 "{"
Out 2 "}"
Out 1 "}"

Out 1 "[INDEPENDENT]"
Out 1 "{"
Out 2 "Race=HUMAN"
Out 2 "Base=Empire"
Out 2 "Logo=gfx\\interface\\Ikonok\\Independent\\semleges_ikon.tga"
Out 2 "LogoMdl=gfx/interface/Ikonok/Independent/semleges.bmod"
Out 2 "MaxFuel=2"
Out 2 "Color=93,161,197"
Out 2 "Flare=`"`""
Out 2 "IsRealEmpire=0"
Out 2 "IsRealEmpireOrIndependent=1"
Out 2 "Money=50000"
Out 2 "Neutral=Empire1,Empire2,Empire3,RndAttackers"
Out 2 "SeenOnEmpireInfoScreen=0"
Emit-NameBlock 2 "#iNEW_EMPIRE20#"
Out 2 "[Invention states]"
Out 2 "{"
Out 2 "}"
Out 1 "}"
Out 0 "}"

Out 0 "[Heroes]"
Out 0 "{"
Out 0 "}"

# ---------------------------------------------------------------------------
# Write level.inf + copy dummy .grd / .scp files
# ---------------------------------------------------------------------------
if (-not (Test-Path -LiteralPath $DestMap)) {
    New-Item -ItemType Directory -Path $DestMap | Out-Null
}

$content = ($sb -join "`r`n") + "`r`n"
$ascii = New-Object System.Text.ASCIIEncoding
[System.IO.File]::WriteAllText((Join-Path $DestMap "level.inf"), $content, $ascii)

$grdSource = Join-Path $SourceMap "brongul system.grd"
foreach ($sys in @($sysHome1, $sysMid1, $sysHome2, $sysMid2, $sysHome3)) {
    $grdDest = Join-Path $DestMap "$($sys.systemName) system.grd"
    Copy-Item -LiteralPath $grdSource -Destination $grdDest
}

Copy-Item -LiteralPath (Join-Path $SourceMap "friends.scp") -Destination (Join-Path $DestMap "$($MapName.ToLower()).scp")

# ---------------------------------------------------------------------------
# Add/update the [MULTIDESC_NOVA] GameText entries (byte-safe, idempotent)
# ---------------------------------------------------------------------------
function Update-GameText([string]$path, [string]$key, [string]$text) {
    if (-not (Test-Path -LiteralPath $path)) { Write-Host "skip (missing): $path"; return }
    $bytes = [System.IO.File]::ReadAllBytes($path)
    $ascii = [System.Text.Encoding]::ASCII
    $all = $ascii.GetString($bytes)
    $keyMarker = "[$key]"
    $ki = $all.IndexOf($keyMarker)
    if ($ki -ge 0) {
        # key exists: replace the text on the following line
        $lineEnd = $all.IndexOf("`r`n", $ki)
        $nextLineStart = $lineEnd + 2
        $nextLineEnd = $all.IndexOf("`r`n", $nextLineStart)
        if ($nextLineEnd -lt 0) { $nextLineEnd = $all.Length }
        $old = $all.Substring($nextLineStart, $nextLineEnd - $nextLineStart)
        if ($old -eq $text) { return }
        $new = New-Object byte[] ($bytes.Length - ($nextLineEnd - $nextLineStart) + $text.Length)
        [Array]::Copy($bytes, 0, $new, 0, $nextLineStart)
        $t = $ascii.GetBytes($text)
        [Array]::Copy($t, 0, $new, $nextLineStart, $t.Length)
        [Array]::Copy($bytes, $nextLineEnd, $new, $nextLineStart + $t.Length, $bytes.Length - $nextLineEnd)
        [System.IO.File]::WriteAllBytes($path, $new)
        Write-Host "GameText updated: $path"
        return
    }
    $needle = $ascii.GetBytes("[JOB_01]")
    $pos = -1
    for ($i = 0; $i -lt $bytes.Length - $needle.Length; $i++) {
        $match = $true
        for ($j = 0; $j -lt $needle.Length; $j++) { if ($bytes[$i + $j] -ne $needle[$j]) { $match = $false; break } }
        if ($match) { $pos = $i; break }
    }
    if ($pos -lt 0) { throw "anchor [JOB_01] not found in $path" }
    $ins = $ascii.GetBytes("[$key]`r`n$text`r`n")
    $new = New-Object byte[] ($bytes.Length + $ins.Length)
    [Array]::Copy($bytes, 0, $new, 0, $pos)
    [Array]::Copy($ins, 0, $new, $pos, $ins.Length)
    [Array]::Copy($bytes, $pos, $new, $pos + $ins.Length, $bytes.Length - $pos)
    [System.IO.File]::WriteAllBytes($path, $new)
    Write-Host "GameText updated: $path"
}

Update-GameText (Join-Path $GameDir "Game_Inf\GameText\English\GAMETEXT_NEW_E.txt") "MULTIDESC_NOVA" "Five solar systems, three empires, a chaotic web of jump routes."
Update-GameText (Join-Path $GameDir "Game_Inf\GameText\German\GAMETEXT_NEW_G.txt") "MULTIDESC_NOVA" "Fuenf Solar-Systeme, drei Imperien, ein chaotisches Netz aus Sprungrouten."

Write-Host "Done: $DestMap"
Write-Host "  level.inf, $($MapName.ToLower()).scp, 5 dummy .grd files"
