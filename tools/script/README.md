# ScpEditor

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/) · [Scripting reference](#scripting-reference) · [Command catalog](#command-catalog)

ScpEditor opens Haegemonia mission scripts in Tree and Blocks views. Back up the level folder before editing. Save as packed `.scp` for the game and export `.xml` for comparison.

> **Conditions:** sibling tests are **OR** alternatives. Nest a test to require **AND**. Earlier tools 1.2 builds displayed these labels backwards. Existing files keep their original nesting. [Example from Earth 1](#how-conditions-combine)

## Editing conditions safely

- **Guard one action:** select the action or one of its parameters and insert or paste a condition. ScpEditor puts the test and that action together in a new `Commands` group. Undo restores the original layout in one step.
- **Guard a whole group:** select the group before adding a test. Fill in **(enter condition)** before saving. Use **F7** to locate incomplete, ignored or always-passing tests.
- **Disable a group:** select the group and press **Ctrl+R**. If you mute its last test instead, the editor asks for confirmation because this can let the actions run unconditionally. Blocks keeps inherited `REM` shading even when Focus hides the disabled parent.

## Build

Build with `.\tools\script\build.bat` from the workspace root using w64devkit. Launch `tools\bin\scpeditor.exe`. [tests/](tests/) contains operation and UI checks.

With the game folder on the first line of `tools\script\deploy.local.txt`, each successful build also installs and verifies `scpeditor.exe` in that folder. Close the editor before rebuilding. Use `.\tools\script\build.bat local` to skip installation for one build, or remove the local configuration file to disable it.

## Blocks view

Choose **Blocks** on the toolbar or press **F6**. For a large mission, start with **Outline**, select a group or event and click **Focus**. This isolates that branch. **Show all** returns to the script; **Expand** opens the current scope. Search and timer results reveal their target even if its group is folded.

- Click an argument on a command to edit its value in the inspector. Short `Set` commands display both editable values on a single line. Click **+ more** to see the rest of a long argument list.
- Click a card to select the entire branch. Double-click a condition to edit its expression, or a linked script to open it. The indentation shows which conditions are children of others.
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
2. Use **Ctrl+K** to filter the palette by name, description or parameter. Double-click a row or press Enter to insert it. **Insert** in the tree opens a searchable command picker. Check the starter fields against a working example. Entries marked `()` insert a function name and empty parentheses into the selected condition or parameter. Supply the arguments yourself.
3. The inspector shows raw script expressions. For a string literal, type `"MainTimer"` including the quotes. For a variable or function, type `$SelectEntityID` or `GetActSolarSystem()` without quotes. Editing a comment does not rewrite the value, type or missing attributes.
4. Use **F7** to validate. Select a result to visit its node. Errors block saving; warnings cover unfamiliar names and types, unusual stock structures and unresolved links. **Changes** lists edits since opening or saving. Save also presents a review with the destination, warnings and changed fields.
5. **Ctrl+S** saves packed SCP. When starting from XML, choose a `.scp` destination. **Ctrl+Shift+S** saves to a new packed path. **File → Export XML copy** writes text without switching the current document or clearing its unsaved edits.

The tree uses blue for commands, orange for conditions, purple for events, green for script links and gray for Rem branches. Right-click a node for Insert. Drop a branch near a row's edge to reorder it, or in the middle of a compatible group to move it inside. Escape cancels dragging.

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

Link navigation handles relative paths, `Game_Inf/Levels/...` paths and `.scp.xml` counterparts in a decoded levels tree. [Validation](src/review.inc) follows `Include` links to detect cycles and checks `CallScript` and `RunScript` destinations. F7 can catch a missing file or malformed lifetime, but it doesn't evaluate expressions or check every command's arguments.

## Format support

- **Game files:** all 170 `.scp` files checked under `Game_Inf/Levels` use a four-byte little-endian uncompressed length followed by a zlib stream, including the Adler-32 checksum. The [codec](src/inflate.cpp) checks the length, compressed data and checksum.
- **Text files:** ScpEditor also opens text `.scp` and `.xml`. Steam's level and include loaders check the first eight bytes for the `<script>` marker after case conversion. A declaration, BOM or leading whitespace can send XML down the packed-file path. Use **Save packed SCP** for the mission and its linked scripts. Renaming an XML export doesn't pack it.
- **XML:** the [parser](src/model.cpp) requires one `Script` root and matching tags. It rejects invalid control characters. Untouched content retains comments, CDATA and mixed text. Limits: 32 MiB uncompressed, 128 levels and 200,000 elements.
- Saves use a verified, same-directory temporary file and replace the destination only after a successful write. No `.bak` files are created. New, Open, linked navigation and Close offer Save / Discard / Cancel. A failed save leaves the current document open.
- Undo keeps the last 100 snapshots. Browsing and expanding nodes does not modify the script.

## Scripting reference

These notes cover the Windows Steam version of *Haegemonia: Legions of Iron* v1.10. The examples come from installed scripts under `Game_Inf/Levels`. The interpreter rules below come from static analysis of `Game.exe`. [Verification notes](#verification-notes)

### How conditions combine

Put the tests and the actions they guard in the **same `Commands` group**. The engine tries the group's direct `Condition` children in order. For each one:

1. If the expression is false, try the next sibling. Skip this condition's children.
2. If it is true, apply the same test to its nested conditions. A true expression with no active children passes.
3. Stop at the first passing alternative. If no alternative passes, skip the group's actions on this visit. A group with no active conditions passes unconditionally.

For example, the closing group in `Episode1 earth1/Earth1_anim1.scp` has this shape (spacing simplified):

```text
Commands
  Condition: GetTimer("anim1") > 36
    Condition: Not IsMessageInPuffer("VC_1_1_8")
  Condition: not ^ANIMPLAY
  Command: MoveEntityInstant
  …
```

The group can run **either** when the timer is past 36 **and** the message has left the buffer, **or** when `^ANIMPLAY` is false. The second route doesn't wait for the timer. For `A AND (B OR C)`, put `B` and `C` side by side under `A`.

Select a condition and choose **Condition (sibling / OR)** to add an alternative, or **Nested condition (AND)** to add a requirement. Tree and Blocks show the first active test as **IF**, the first test under another condition as **AND**, and later alternatives at either level as **OR**.

New expressions start blank. The palette's **Conditions** entry [creates a `Commands` group](src/editing.inc) with a blank `Condition` inside it. Don't add a `<Conditions>` wrapper in XML. Validation blocks blank expressions and warns about a literal `true` with no active nested requirements. Such an alternative bypasses its siblings at that level.

The ordinary action handler skips tests directly under `Command`. ScpEditor prevents dropping a condition there. Existing files with this structure, including two `Message` actions in `episode2 m1.scp`, open without automatic changes. **F7** and the save review flag the ignored tests. To make one take effect, put the test and action side by side in their own `Commands` group.

### Repetition and disabled branches

The game revisits pending groups on script updates. A false group test skips its body; other groups can still run. Two separate `Commands` groups can both fire on the same update. If the first changes a variable, that can affect the second.

- On a normal action, `Lifetime="1"` removes the action after one execution. A larger positive value counts down. `Lifetime="0"` leaves it available on later visits. New commands start at `1`. Set this explicitly when copying an action.
- A lifetime counts executions, not elapsed seconds. A repeating group cannot bring back a spent child. To keep assigning a variable while a condition holds, give the **`Set` action** lifetime `0`. To award money only once, give **`AddMoney`** lifetime `1`.
- `Rem="1"` disables a branch. `Rem="0"` is active. **Ctrl+R** toggles the flag. Muting a **condition** removes that test from consideration. If it was the only test, the actions can now run unconditionally. Mute the **whole group** to disable its actions.

### Parameters and expressions

`Command` contains an action name. Its `Parameters` list supplies **named fields**. In XML the field name is the text of the `Parameter` element; the expression goes in `Value`. For example, compare this shortened `Earth1_anim1.scp` action with the inspector:

```xml
<Command Lifetime="1">StartTimer
  <Parameters>
    <Parameter Type="String" Value="&quot;anim1&quot;">TimerID</Parameter>
    <Parameter Type="Number" Value="0">MaxValue</Parameter>
  </Parameters>
</Command>
```

Type `"anim1"` in the inspector, including the quotes. Only the XML needs `&quot;`. A `String` field can also contain an expression: `$SelectEntityID` reads a variable, while `"$SelectEntityID"` is literal text.

| Example from a mission | How to read it |
| --- | --- |
| `Set` with `Variable=%NumberOfUnits`, `Value=Random(3,6)` | `Ep3m1.scp` assigns a random number. Select the **Value** parameter to insert `Random()` from the palette. |
| `Variable=^ANIMPLAY`, `Value=False` | A Boolean flag in `Earth1_anim1.scp`. |
| `Variable=$solsys`, `Value=getactsolarsystem()` | `camsave.scp` stores the current system ID. |
| `Variable=!campos`, `Value=getpos("camera")` | The same script stores a position vector. |
| `GetValue2Difficulty(1, 1, 2)` | `Earth_2.scp` uses this expression as the value of `%DiffTest`. |

### Timers

`StartTimer` takes `TimerID` and `MaxValue`. Starting it resets the elapsed value to zero. An active timer advances by one per eligible script update. It does not measure wall-clock time. A repeating `StartTimer` can keep resetting the timer before it reaches your threshold.

- For elapsed time, `Earth1_anim1.scp` starts `"anim1"` with `MaxValue=0` and tests `GetTimer("anim1")=18`. A new timer with a zero maximum counts up without a limit.
- For a countdown, `RandomEvents/heroorganizer.scp` starts `"NEXTheroOCCURANCE"` with `MaxValue=random(1000,1300)` and tests `GetTimerRemaining("NEXTheroOCCURANCE")<2`. With a positive maximum, remaining time is the maximum minus elapsed time, floored at zero.
- A missing timer lookup starts with a result of `-1`. That also satisfies `<2`. Start the timer before testing it. Use **Ctrl+T** to locate starts, stops and reads in the open script.

### Select and Switch

`Select` visits candidates and checks its conditions for each one. In `Episode1 earth2/Earth_2.scp`, find **1st attack fighters**:

| Field | Value | Meaning |
| --- | --- | --- |
| `SelectType` | `"Squad"` | Inspect squads. |
| `OwnerID` | `"Player"` | Restrict the selection to the player. |
| `EntityIDVariable` | `"SelectEntityID"` | Read the current ID as `$SelectEntityID`. |
| `EntityNrVariable` | `"SelectItemNr"` | Read the numeric output as `%SelectItemNr`. |

The condition compares `Distance($SelectEntityID,"Sun")` with `Distance("Mars","Sun")+1000`. A match sets `%ObjectiveFinished` to `1`. Ordinary per-action lifetime cleanup is suppressed inside the selection loop, so the first candidate doesn't consume the body. Set the lifetime on `Select` itself to control repeat visits.

The installed scripts use `Squad`, `SpaceEntity`, `SolarSystem`, `Planet`, `JumpNode`, `Hero` and `Empire`. The native selector also checks for `Invention`. `Sun` could not be verified in this build. A new `Select` supplies the two output variables and `SelectType="Squad"`. Add a `SolarSystem` parameter only if you want to limit the selection to a specific system. Existing filters are preserved.

`Switch` chooses the **first matching child group**. In `RandomEvents/RANDOMEVENTS.scp`, the outer test is `NOT %EventSelected=0`; child groups test individual values. Put a catch-all group last. **`Jump` orders an entity through a wormhole.** It doesn't select a `Switch` branch.

### Linked scripts and events

| Node | Behavior | Example |
| --- | --- | --- |
| `Include` | Loads the linked nodes into the current script tree. They use the current script context. | `Ep5m5.scp` includes `counterE5M5.scp` and `../randomevents/heroorganizer.scp`. |
| `CallScript` | Starts a child script and suspends the caller's normal processing, including its timer update, until the child finishes. | `Earth_1.scp` calls `Earth1_anim1.scp`. |
| `RunScript` | Launches a separate script without waiting for completion. | `heroorganizer.scp` launches both player and AI hero event scripts. |
| `Return` | Ends the current script. Use it for an explicit exit, including from a called script. | `Earth1_anim1.scp` contains a `Return`. |

Put event handlers directly under `Script`. All 214 event nodes in the survey were there, and the editor rejects nested events. Examples include `OnDeath`, `OnAbortAnim`, `OnDestinationReached`, `OnProductionFinished`, `OnJumpEnd` and `OnJumpToSignaller`.

## Command catalog

Use the **action** column for `Command` nodes and the **expression** column for calls inside conditions or parameter values. The lists reflect usage in the installed files, including disabled branches. They don't establish that every use is reachable. Names are grouped without regard to capitalization.

### Named fields to check first

These are examples of field sets. Preserve other fields on the original action, especially when editing `CreateEntity`.

| Action | Fields seen in scripts |
| --- | --- |
| `Set` | `Variable`, `Value` |
| `StartTimer` / `StopTimer` | `TimerID`, `MaxValue` to start; `TimerID` to stop |
| `AddMoney` | `EmpireID`, `Value` |
| `AddPopulation` | `EmpireID`, `PlanetID`, `Value` |
| `AddXP` | `EntityID`, `XP` |
| `AISetMode` | `EntityID`, `Mode`; some orders add `TargetEntityID` |
| `MoveEntity` | `EntityID`, `Position`; some orders add `Speed` |
| `Jump` | `EntityID`, `WormholeID` in all 33 occurrences. `Ep2m4.scp` sends `"diplomat"` through `"alpha_to_sun"`. |
| `SetInventionStatus` | `InventionID`, `EmpireID`, `Status` |
| `CreateEntity` | All 303 occurrences have `ID`, `BaseID` and `OwnerID`. Copy a similar object for the other fields, such as `StartPos`, `SolarSystem`, `Formation`, `Rank`, `Visible` and `Script`. `"WEDGE3D"` is a formation value. |

### Names used in the installed scripts

| Area | Actions | Expressions |
| --- | --- | --- |
| Flow and timers | `Set`, `StartTimer`, `StopTimer`, `Pause`, `RndSelectInit`, `Log` | `GetTimer`, `GetTimerRemaining`, `Random`, `RndSelect`, `GetRndEventProbability`, `IsEQ`, `Mid`, `Str` |
| Missions and goals | `Win`, `Lose`, `SetNextScenario`, `ChangeObjective`, `Message`, `GeneralMessage`, `SetMusicLevel` | `GetLevelNr`, `GetCampaignMode`, `GetDifficultLevel`, `GetValue2Difficulty`, `IsMessageInPuffer`, `IsMultiPlayer` |
| Saved state | `SaveEntity`, `SaveSystem`, `LoadSystem`, `SaveVariable`, `LoadVariable`, `ResetSlot` | |
| Heroes | `AddHeroXp`, `AssignHero`, `MoveHeroPool`, `HeroMessage` | `FindHero`, `GenerateName`, `GetHeroAssignedTo`, `GetHeroAssignedToType`, `GetHeroLimit`, `GetHeroSkill`, `GetMainHeroRank` |
| Economy | `AddMoney`, `SetMoney`, `SetContinousIncome`, `SetTraderCashInMission`, `MineAsteroid` | `GetMoney`, `GetContinousIncome`, `GetTraderCashInMission`, `GetUpkeep`, `GetOreContent`, `GetOreMined` |
| Worlds and population | `SetPlanetOwner`, `SetPlanetType`, `AddPopulation`, `SetPopulation`, `SetPopGrowthPlanet`, `PopTransport`, `SetMoral`, `SetMineAbundance`, `SetProdBonusPlanet`, `Terraform`, `ReverseTerraform` | `GetPopPlanet`, `GetPopSystem`, `GetMorPlanet`, `GetPlanetRadius`, `IsMaxPopulation`, `CanTerraform`, `CanReverseTerraform`, `GetAllColonies`, `GetSystemColonies` |
| Research and production | `AddResearchPoints`, `CheatResearchInventions`, `SetInventionPercentage`, `SetInventionStatus`, `SetResearchInfo`, `SetProductionInfo` | `GetResearchPoints`, `GetResearchingInvention`, `GetInventionPercentage`, `GetInventionStatus`, `GetInventionRPCost`, `GetMultiPlayerResearchLimit`, `GetTechLevel`, `IsProductable`, `IsUnderProduction` |
| Empires and spying | `SetEmpireRelationAlly`, `SetEmpireRelationNeutral`, `SetEmpireRelationWar`, `EnableSpyInfo`, `StartSpying` | `GetEmpireRace`, `GetEmpireRelation`, `GetPlayerEmpireID`, `IsPlayerEmpire`, `IsRealEmpire`, `GetStolenTechnologiesNumber` |
| Units | `CreateEntity`, `DeployEntity`, `DeployEntityInstant`, `Destruct`, `DamageEntity`, `AddXP`, `SetEntityName`, `SetEntityOwner` | `Find`, `FindShip`, `CountType`, `GetEntityName`, `GetEntityOwner`, `GetEntitySystem`, `GetEntityType`, `GetSquadNumber`, `GetCurrentHP`, `GetCurrentHPPercent`, `IsDeployed` |
| Unit state | `MakeActive`, `MakePassive`, `MakeInvulOn`, `MakeInvulOff`, `SetVisibleOn`, `SetVisibleOff`, `SetHiddenOn`, `SetHiddenOff`, `SetWorldOn`, `SetWorldOff`, `EntitySetSignedOn`, `EntitySetSignedOff`, `StrandedEntityOn`, `StrandedEntityOff`, `SetRadarrangesOn`, `SetRadarrangesOff` | `IsSigned`, `Damaged`, `Destroyed`, `AllDestroyed`, `AllUnitDestroyed`, `Detected`, `AnyDetected`, `IsEnemyDetectedIn` |
| Orders and AI | `AIAddPatrolPos`, `AISetMode`, `AISetDistance`, `AIControlOn`, `AIControlOff`, `SetEntityGuardByAIOn`, `SetEntityGuardByAIOff`, `AttackEntity`, `AttackEnemyIn`, `StopEntity` | `IsInBattle` |
| Movement | `MoveEntity`, `MoveEntityInstant`, `MoveEntityRelative`, `SetPathfindingOn`, `SetPathfindingOff`, `SetTracktorBeamOn`, `SetTracktorBeamOff` | `GetPos`, `GetCollisionPos`, `GetShipSpeed`, `Distance`, `DistancePos`, `IsTravelling`, `IsTravellingIn` |
| Systems | `SetActSolarSystem`, `Jump`, `EnableWormhole`, `DisableWormhole`, `SetWormholeTarget`, `SetWormholeFast`, `SetWormholeNormal`, `SetWormholeSlow` | `GetActSolarSystem` |
| Camera | `AnimModeOn`, `AnimModeOff`, `CameraPlay`, `CameraPlayK`, `CameraRec`, `CameraPosSetRelativeInstant`, `TCamSetPos`, `TCamSetPosEntity`, `TCamSetPitch`, `TCamSetPitchEntity`, `TCamSetRot`, `TCamSetRotEntity`, `TCamSetDist`, `TCamFollow`, `TCamFollowOff`, `TCamContRot`, `TCamContRotOff` | `TCamGetDist`, `TCamGetPitch`, `TCamGetRot` |

**Palette examples:** use `GetDifficultLevel()` as in `battletest.scp` and `evt_rndattack.scp`. Keep unusual spellings such as `SetContinousIncome`, `SetTracktorBeamOn` and `IsProductable`. For example, `evt_luck_foundation.scp` tests `IsProductable(3, $SelectedEmpire)`, and `Ep2m3.scp` uses `RndSelect(30)` as a condition. See the [palette source](src/catalog.cpp) for the available templates.

<details>
<summary>Additional names found in the Steam executable</summary>

These names match the script registration pattern, but the survey didn't find corresponding action names or expression calls. Check their arguments and behavior in a test mission before relying on them.

- **Units and AI:** `AddHeroSkill`, `Colonize`, `DeployDrone`, `DeployMine`, `EmpireAIControlOff`, `EmpireAIControlOn`, `Follow`, `ReconSystem`, `SetSkyWalkerEffekt`, `TypeDestroyed`.
- **Missions and research:** `Beep`, `EnableDemoModeLogos`, `RestartLevel`, `SetGlobal`, `SetPlanetSurface`, `SetResearchPoints`.
- **Queries:** `GetAccessibleInvention`, `GetHeroType`, `GetLargestColony`, `GetMTime`, `GetPitchEntity`, `GetProductionCapacity`, `GetRotEntity`, `GetSkipAnimation`, `GetSmallestColony`, `GetSpentResearchPoints`, `IsAttackedBySpy`, `IsCameraRotStopT`, `IsCameraStopT`, `IsEnableWormhole`, `IsEntityDetectedIn`, `IsScreenActive`, `IsSelected`, `IsSignedAll`.
- **Camera:** `CameraFollowPos`, `CameraFollowPosInstant`, `CameraFollowRot`, `CameraGetPos`, `CameraPosSet`, `CameraPosSetInstant`, `CameraPosSetRelative`, `CameraSetDist`, `CameraSetDistInstant`, `CameraSetPitch`, `CameraSetPitchInstant`, `CameraSetRot`, `CameraSetRotInstant`, `CameraSpeedRot`, `LinearCameraOff`, `LinearCameraOn`.
- **Free camera and animation:** `FCamFollow`, `FCamFollowOff`, `FCamSetPitch`, `FCamSetPitchRel`, `FCamSetPos`, `FCamSetPosRel`, `FCamSetRot`, `FCamSetRotRel`, `TCamSetDistRel`, `TCamSetPitchRel`, `TCamSetPosRel`, `TCamSetRotRel`, `TCamStopContRot`.

</details>

### Verification notes

Checked against the [tools 1.2 source](src/), 170 installed SCP files and Steam `Game.exe` (SHA-256 `54e0f8f7571e04e4793a4496e437c1d1e51066d98b0366ebda384c695843cd52`). For readers checking the disassembly, these are 32-bit virtual addresses:

| Behavior | Where to look |
| --- | --- |
| Group conditions | `0x881CB1` calls `0x884D24` at `0x882734`. The evaluator recurses on a passing parent at `0x88539B` and advances to a sibling on failure at `0x8853EF`. |
| Lifetime, `Rem`, `Switch` | `0x88648E`, `0x886A9C`, `0x88014C` |
| Script update, linked scripts, selection | `0x87F85E`, `0x88732C`, `0x885F69`, `0x88A63A` |
| Timer start, remaining time, increment | `0x8D52DE`, `0x8D58FB`, `0x8D5A9D` |

The catalog cross-check matched 261 distinct names in native script constructors. It does not certify every signature. `Win2` and `ExplosionDamage` were in the old list but had no match in either check. The rules and examples above were checked offline, without playing through the missions.
