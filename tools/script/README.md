# ScpEditor

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/) · [Scripting reference](#scripting-reference)

Native Win32 GUI editor for Haegemonia SCP mission scripts (Tree and Blocks views). Built with
w64devkit (GCC), no external dependencies.

## Build

Build with `.\tools\script\build.bat` from the workspace root. Launch `tools\bin\scpeditor.exe`. [tests/](tests/) contains operation and UI checks.

With the game folder on the first line of `tools\script\deploy.local.txt`, each successful build also installs and verifies `scpeditor.exe` in that folder. Close the editor before rebuilding. Use `.\tools\script\build.bat local` to skip installation for one build, or remove the local configuration file to disable it.

## Blocks view

Choose **Blocks** on the toolbar or press **F6**. For a large mission, start with **Outline**, select a group or event and click **Focus**. This isolates that branch. **Show all** returns to the script; **Expand** opens the current scope. Search and timer results reveal their target even if its group is folded.

- Click an argument on a command to edit its value in the inspector. Short `Set` commands display both editable values on a single line. Click **+ more** to see the rest of a long argument list.
- Click a card to select the entire branch. Double-click a condition to edit its expression, or a linked script to open it. The colored cards and indentation show the original order and nesting, including IF, AND and OR.
- Drag a command from the palette or move an existing card. Drop on a group's center to append inside it or near a card's edge to insert before or after that branch. Right-click for the full Insert menu.
- The two views share selection, edits and undo history. Switching views, focusing a group, zooming or folding cards does not edit the script. Save always writes the whole document.

| Shortcut | Action |
| --- | --- |
| F6 or Ctrl+1 / Ctrl+2 | Switch views or choose Tree / Blocks directly |
| F8 | Hide or restore the command palette for more room |
| Ctrl+Enter / Esc | Focus the selected group or enclosing section / leave focus while in Blocks |
| Ctrl+wheel or Ctrl+plus/minus | Zoom Blocks from 70% to 160%; Ctrl+0 resets |
| Up / Down, Left / Right | Select cards, fold or step into a branch |
| Space / Enter | Toggle a fold / edit the selected field |

Like the map editor, ScpEditor uses the Windows message font and opens at 1440 × 900 pixels, capped to the available desktop. Block zoom is independent of the window size. Drag the panel dividers to adjust the available space. The inspector scrolls when the fields exceed its height.

## Editing a mission

1. Open a packed `.scp` or decoded `.xml` with **Ctrl+O**. Drag the dividers to resize the palette, tree and inspector.
2. Use **Ctrl+K** to filter the palette by name, description or parameter. Double-click a row or press Enter to insert it. **Insert** in the tree opens a searchable command picker. Templates provide editable starter parameters. Fill in IDs, paths and values and remove optional arguments you don't need. Functions marked `()` insert into a selected condition or parameter.
3. The inspector shows raw script expressions. For a string literal, type `"MainTimer"` including the quotes. For a variable or function, type `$SelectEntityID` or `GetActSolarSystem()` without quotes. Editing a comment does not rewrite the value, type or missing attributes.
4. Use **F7** to validate. Select a result to visit its node. Errors block saving; warnings cover unfamiliar names and types, unusual stock structures and unresolved links. **Changes** lists edits since opening or saving. Save also presents a review with the destination, warnings and changed fields.
5. **Ctrl+S** saves packed SCP. When starting from XML, choose a `.scp` destination. **Ctrl+Shift+S** saves to a new packed path. **File → Export XML copy** writes text without switching the current document or clearing its unsaved edits.

The tree uses blue for commands, orange for conditions, purple for events, green for script links and gray for Rem branches. Right-click a node for Insert, including sibling conditions (AND) and nested conditions (OR). Events go at the script root. Drop a branch near a row's edge to reorder it, or in the middle of a compatible group to move it inside. Escape cancels dragging.

| Shortcut | Action |
| --- | --- |
| Ctrl+F / F3 | Search the current script, including labels, comments, arguments and expressions |
| Shift+F3 | Find variable references; clear the filter to see all variables |
| Ctrl+T | Find timer starts, stops and uses; select a row to edit it in the tree |
| F4 / Alt+Left | Follow Include, CallScript or RunScript / return to the previous script |
| Ctrl+C / Ctrl+V in the tree | Copy and paste a branch, including across documents |
| Ctrl+Z / Ctrl+Y | Undo / redo, including selection and expanded branches |
| Ctrl+Left / Ctrl+Right | Collapse / expand branch; add Shift for the whole tree |
| Del / Ctrl+D / Ctrl+R | Delete / duplicate / toggle Rem in the tree |
| Alt+Up / Alt+Down / F2 | Move the selected node / focus its inspector field |

Link navigation handles relative paths, `Game_Inf/Levels/...` paths and `.scp.xml` counterparts in a decoded levels tree. Validation follows inline includes to check for cycles. Templates and validation are editing aids; the game still determines runtime behavior.

## Format support

- Opens packed .scp (little-endian u32 size + zlib stream) and text .scp/.xml.
- **Save (Ctrl+S) writes PACKED .scp** - the game's mission loader is not
  reliable with text .scp files (a text file in the include chain breaks the
  whole mission script: timers/dialogues/tasks all stop working), so the
  packed format is the default. The game's own shipped scripts are all packed.
- The packer writes the full zlib stream INCLUDING the ADLER32 trailer -
  without it the game's zlib inflate rejects the file ("ZLib Error: ...")
  and the script fails to load. (Earlier builds omitted the trailer; that
  broke missions in BOTH text and packed form.)
- Attribute values are sanitized on save (NULs/control chars stripped) - an
  embedded NUL ("All\0") from the combo-box text read used to corrupt the
  XML and kill the game's script parser (the e5m5 mission bug).
- Checks the declared length, DEFLATE structure and Adler-32. XML requires one `Script` root and matching tags; comments, CDATA, type spellings and interleaved text are preserved. Limits: 32 MiB uncompressed, 128 levels, 200,000 nodes.
- Saves use a verified, same-directory temporary file and replace the destination only after a successful write. No `.bak` files are created. New, Open, linked navigation and Close offer Save / Discard / Cancel. A failed save leaves the current document open.

## Notes

- Undo keeps the last 100 snapshots. Browsing and expanding nodes does not modify the script.
- [Tests](tests/)

## Scripting reference

Set `Script="Earth_1.scp"` in `level.inf` to run a packed script in the same level folder. The notes below draw on shipped missions, the original `ScriptEditor.exe` tables and Zoltan Gonda's *Scripting.doc* (Digital Reality, 2003).

### Reading a script

- `Script` is the root. A `Commands` group runs its children from top to bottom. A `Command` names an engine operation; its `Parameters` contain `Parameter` nodes with a type and value. In XML a quoted string such as `"MainTimer"` appears as `Value="&quot;MainTimer&quot;"`.
- `Lifetime="1"` runs once, a positive count limits repetitions and `Lifetime="0"` allows repetition. Use a condition to control when a repeating branch fires. ScpEditor marks branches with `Rem="1"` in gray. **Ctrl+R** toggles that flag.
- `Conditions` contains expressions such as `GetTimer("anim1")=18` or `NOT IsMessageInPuffer("VC_1_1_3")`. Siblings combine with AND; nested conditions supply OR alternatives. `Switch` and `Jump` select branches.
- `Set` assigns `Value` to `Variable`. Shipped scripts use variable names such as `$SelectedSystemByRND`, `%Failedmovement` and `^IcarusDead`. Arguments may contain expressions, for example `GetPos("Venus")+[0-2000,2000,0]`.
- `Select` iterates a `SelectType` such as `Squad`, `Planet`, `Hero`, `JumpNode`, `SolarSystem`, `Sun`, `Invention`, `Empire` or `SpaceEntity`. `EntityIDVariable` and `EntityNrVariable` receive the current item. Narrow the set with `SolarSystem`, `OwnerID`, `TypeID`, `Distance` or `Position` before considering a nested iteration.
- Put events such as `OnDeath`, `OnProductionFinished`, `OnDestinationReached`, `OnJumpStart` and `OnJumpEnd` at the root. `Include` shares the caller's variables. `CallScript` returns to its caller; `RunScript` starts a parallel script. End parallel scripts with `Return`.
- The random event organizer `RandomEvents\RANDOMEVENTS.scp` launches `evt_*.scp` files. For localized message IDs such as `"#iOM_MESSAGE#"`, check the active language's files under `Game_Inf\GameText` and the interface files under `Game_Inf\Messages`.

## Command catalog

These names come from the original editor tables. Parentheses highlight parameters, not necessarily complete signatures. Use **Ctrl+K** or the [editor catalog](src/catalog.cpp) for the templates in tools 1.2.

**Heroes / XP / skills**
- `AddHeroSkill(skill, heroid)` — grant a skill to a hero
- `AddHeroXp(xpamount)`, `AddXP(entityid)` — grant experience
- `AssignHero(targetentityid)` — put a hero into an entity
- `MoveHeroPool` — move hero to/from pool
- `GenerateName` — random name from the name generator
- `FindHero`, `GetHeroLimit`, `GetHeroSkill`, `GetHeroType`, `GetHeroAssignedTo`,
  `GetHeroAssignedToType`, `GetMainHeroRank`, `HeroMessage` (accept/decline dialog)

**Money / population / research**
- `AddMoney(value, empireid)`, `SetMoney`, `GetMoney`, `SetContinousIncome`,
  `SetTraderCashInMission`, `GetTraderCashInMission`
- `AddPopulation(planetid)`, `SetPopulation`, `GetPopPlanet`, `GetPopSystem`,
  `SetPopGrowthPlanet`
- `AddResearchPoints(points)`, `SetResearchPoints`, `GetResearchPoints`,
  `GetSpentResearchPoints`, `GetResearchingInvention`, `CheatResearchInventions`,
  `SetInventionPercentage(inventionid)`, `SetInventionStatus(status)`,
  `GetInventionPercentage`, `GetInventionStatus`, `GetAccessibleInvention`

**Entities: create / destroy / damage**
- `CreateEntity(searchfreepos, herotype, upkeepmultiplier, visible, startrotangle,
  pathfinding, disableaicontrol, rank, needednrofships, startscale, startrot, startpos,
  raceid, name, baseid)` — the generic creator; BaseID = name of the inf in
  Game_Inf\Bases without extension
- `DeployEntity`, `DeployEntityInstant` — deploy station/base
- `DeployDrone`, `DeployMine` — special deployables
- `Destruct` (param: Detonation bool) — destroy entity
- `DamageEntity(percent)`, `ExplosionDamage`
- `Damaged`, `Destroyed`, `Detected`, `AllDestroyed`, `AllUnitDestroyed`,
  `AnyDetected`, `TypeDestroyed` — event/reaction predicates
- `MakeActive`, `MakePassive`, `MakeInvulOn`, `MakeInvulOff`
- `SetEntityName`, `SetEntityOwner`, `SetVisibleOn/Off`, `SetHiddenOn/Off`,
  `SetWorldOn/Off`, `EntitySetSignedOn/Off`, `StrandedEntityOn/Off`,
  `SetPathfindingOn/Off`, `SetTracktorBeamOn/Off`, `SetEntityGuardByAIOn/Off`,
  `SetSkyWalkerEffekt(weaponid)`
- `SaveEntity(entityname)`, `SaveSystem`, `SaveVariable`, `LoadSystem(slotnumber,
  systemname)`, `LoadVariable(variable)`, `SetGlobal` — persistence across missions
  (campaign carry-over)

**Movement / AI**
- `MoveEntity`, `MoveEntityInstant`, `MoveEntityRelative` (param: EntityID, Position
  VEC3)
- `AttackEntity`, `AttackEnemyIn`, `Follow`, `Find`, `FindShip`
- `AIAddPatrolPos`, `AISetMode(mode)`, `AISetDistance`, `AIControlOn/Off`,
  `EmpireAIControlOn/Off`, `StopEntity`, `MineAsteroid`, `StartSpying(action)`
- `GetShipSpeed`, `GetPos`, `GetRotEntity`, `GetPitchEntity`, `GetEntityType`,
  `GetEntityName`, `GetEntityOwner`, `GetEntitySystem`, `GetSquadNumber`,
  `GetCurrentHP`, `GetCurrentHPPercent`, `GetUpKeep`, `IsInBattle`, `IsTravelling`,
  `IsTravellingIn`, `IsDeployed`, `IsSigned`, `IsSignedAll`, `IsSelected`,
  `IsUnderProduction`, `IsProductable`, `IsRealEmpire`

**Empires / diplomacy / planets**
- `SetEmpireRelationAlly/Neutral/War`, `GetEmpireRelation(targetempireid)`,
  `GetPlayerEmpireID`, `IsPlayerEmpire`, `IsMultiplayer`, `GetCampaignMode`,
  `GetLevelNr`, `GetDifficultyLevel`, `GetTechLevel`, `GetAllColonies`,
  `GetSystemColonies`, `GetLargestColony`, `GetSmallestColony`,
  `GetStolenTechnologiesNumber`
- `SetPlanetOwner`, `SetPlanetSurface(surface)`, `SetMineAbundance`,
  `GetOreContent`, `GetOreMined`, `GetPlanetRadius`, `SetProdBonusPlanet`,
  `GetProductionCapacity`, `Terraform`, `ReverseTerraform`, `CanTerraform`,
  `CanReverseTerraform`, `Colonize`, `PopTransport`
- `GetMorPlanet` (morale), `SetMoral`

**Systems / wormholes / jumping**
- `SetActSolarSystem(systemid)`, `GetActSolarSystem`, `Jump`, `ReconSystem
  (targetsystemid)`, `EnableWormhole`, `DisableWormhole(wormholeid)`,
  `SetWormholeFast/Normal/Slow`, `IsEnableWormhole`

**Timers / flow control**
- `StartTimer(maxvalue)` — timers auto-increment each cycle
- `StopTimer`, `GetTimer(timerid)`, `GetTimerRemaining`
- `Pause`, `Random`, `RndSelect`, `RndSelectInit`, `GetRndEventProbability`,
  `Jump` (jump to a `Switch` target), `RestartLevel`, `SetNextScenario(scenarioid)`

**Messages / objectives / UI**
- `Message`, `GeneralMessage(param0..param9)`, `HeroMessage`
- `ChangeObjective(messageid)`, `SetMusicLevel(level)`, `Beep`,
  `EnableDemoModeLogos`, `IsMessageInPuffer`, `IsScreenActive`
- `Win`, `Lose(message)`, `Win2` (secondary win path)

**Camera (cinematics)**
- `CameraPlay(filename)`, `CameraPlayK`, `CameraRec` (record/playback camera data
  from Cameras\ folder)
- `CameraPosSet(+Instant/Relative/RelativeInstant)`, `CameraFollowPos(+Instant)`,
  `CameraFollowRot(rotate)`, `CameraSetDist(+Instant)`, `CameraSetPitch(pitch,
  +Instant)`, `CameraSetRot(+Instant)`, `CameraSpeedRot(speed)`, `CameraGetPos`
- `FCamFollow(rotlock)/Off`, `FCamSetPitch(+Rel)`, `FCamSetPos(+Rel)`,
  `FCamSetRot(rotation, +Rel)` — free camera
- `TCam*` — animated camera keyframes: `TCamSetPos/SetPosEntity/SetPosRel`,
  `TCamSetRot/SetRotEntity/SetRotRel`, `TCamSetPitch/SetPitchEntity/SetPitchRel`,
  `TCamSetDist/SetDistRel`, `TCamFollow/Off`, `TCamContRot/Off`, `TCamStopContRot`,
  `TCamGetDist/GetPitch/GetRot`, `IsCameraStopT`, `IsCameraRotStopT`
- `LinearCameraOn/Off`, `AnimModeOn/Off` (cutscene mode: input locked, "Y" camera
  toggle)

**Misc / spying**
- `EnableSpyInfo`, `IsAttackedBySpy`, `IsEnemyDetectedIn`, `IsEntityDetectedIn`,
  `IsEq`, `CountType`, `Distance`, `DistancePos`, `Wedge3D(earthlings)`,
  `SetRadarRangesOn/Off`, `SetSkyWalkerEffekt`
