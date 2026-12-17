# ScpEditor

> The text in this README was written by AI.

[First edit](#editing-a-mission) · [Conditions](#editing-conditions-safely) · [Shortcuts](#shortcuts) · [Scripting reference](#scripting-reference) · [Command catalog](#command-catalog) · [Build](#build) · [All tools](../README.md)

ScpEditor lets you change what happens in a Haegemonia mission and when it happens. Open `scpeditor.exe` and click **Blocks** to see the mission as a series of cards.

## Editing a mission

**Which file do I open?** Look for your mission under `Game_Inf\Levels`. If there are several `.scp` files, the **Script** entry in `level.inf` names the starting one. For a custom map, you can also find it in Map Editor under **General settings → Script**. Keep a copy of the original mission folder outside the game before editing.

### Try it: make a message appear later

1. Press **Ctrl+O** and open `Earth1_anim1.scp` from your copy of `Game_Inf\Levels\Episode1 earth1`.
2. Click **Blocks**, then **Find**. Search for `message02`, select the group and click **Go to**.
3. Double-click the orange **IF** card. In **Condition expression** on the right, change `GetTimer("anim1")=18` to `GetTimer("anim1")=20`.
4. Click **Changes**. You should see one edit. Close the list, then press **Ctrl+Z** to undo it or **Ctrl+S** to save your copy.

That group now waits for timer `anim1` to reach 20 instead of 18. The asteroid moves later too, because the same condition controls both the message and the movement. [Timer counts](#timers) are game updates, not seconds.

## Editing conditions safely

A condition means **“only do this if…”**

> **IF** the player owns Mars, **THEN** give them 5,000 credits.

Right-click the **action** you want to control, or a **group** for several actions. Choose **Insert → Condition (sibling / OR)**. Double-click **(enter condition)** and type the test on the right, like `GetTimer("anim1")=20` in the timer example. ScpEditor arranges the blocks for you.

To add another test, right-click the first one:

- **OR** means either is enough: the player owns Mars **or** Earth.
- **AND** means both are required: the player owns Mars **and** Earth. Choose **Nested condition (AND)**.

**To turn off the reward, select the group and press Ctrl+R.** It turns gray. Disabling just the condition removes the Mars check, so the player could get paid anyway.

## Blocks view

**Too many cards?** Click **Outline** to see the main sections. Select one and click **Focus** to work on just that section. **Expand** opens the groups in view. **Show all** brings the rest of the mission back. Saving always saves the whole open script.

- **Change a value:** click the value on a card and type in the right panel. On a `Set` card, the left side is the variable and the right side is what goes into it. Click **+ more** for hidden fields.
- **Add an action:** select a group, press **Ctrl+K**, search the command list on the left and double-click a result. Check the starter values. For a complex action like `CreateEntity`, it's often easier to duplicate a working one with **Ctrl+D**.
- **Move an action:** drag its title. Drop it in the middle of a group to put it inside, or near the top or bottom edge of a card to put it before or after. **Esc** cancels a drag.
- **Follow a link:** double-click a green card to open the linked script. **Back** returns to the previous file. Search and **Timers** look only in the open file.
- **See the full structure:** press **F6** for Tree view. Blue means action, orange means condition, purple means event, green means link and gray means disabled. Both views share your edits and undo history.

### What do I type in a field?

| To enter… | Type | Why |
| --- | --- | --- |
| A number | `5000` | Numbers don't need quotes. |
| The name of a timer | `"MainTimer"` | Quotes mean “use this exact text.” |
| The ID of the selected object | `$SelectEntityID` | The game looks up the value. In quotes it would use the name itself. |
| A random number | `Random(3,6)` | An entry marked `()` inserts a function. Fill in the values it needs between the parentheses. |

## Checking and saving

Press **F7** and select a result to go to the problem. **Errors** block saving. **Warnings** let you save. Some original missions already have warnings. F7 checks the script's structure and links, but it can't tell you whether a mission plays as intended.

| If you see… | What to do |
| --- | --- |
| **Missing Condition text** | Fill in **(enter condition)** or undo the insertion. Typing `true` just to clear the error can let an action run too early. |
| **The game ignores a condition** | Put the test and action together in a group. [Why this happens](#how-conditions-combine) |
| **All conditions are disabled** | Turn the condition back on, or disable the group if you want to stop its actions. |
| **Missing or unresolved** link | Check the filename and folder. A practice copy may lack shared scripts from `RandomEvents`. |
| A gray card you didn't disable | Click **Show all** if you're in Focus. Check whether a group above the card is disabled. |

Use **Ctrl+S** to save a game-ready `.scp`. Check the destination and changes in the review window before clicking **Save**. **Ctrl+Shift+S** saves under a different name. **File → Export XML copy** makes a readable text copy. You still need to save the `.scp` for the game.

**Saved a copy but nothing changed in the game?** The game still loads the file named by `level.inf` or by the script that calls it. Saving under a new name doesn't update those links. Keep your original outside the game folder, then put the packed `.scp` where the mission expects it. Renaming an `.xml` file won't convert it.

## Shortcuts

For actions like duplicate, delete or disable, click a card title or tree row first. When you're typing in a field, **Delete** edits the text.

| Shortcut | Action |
| --- | --- |
| Ctrl+N / Ctrl+O | New script / open file |
| Ctrl+S / Ctrl+Shift+S | Save packed SCP / save packed as |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+F or F3 | Find text in the open script |
| Ctrl+K / Insert | Search the command list / open the action picker |
| Ctrl+T / Shift+F3 | Find timers / find uses of a variable |
| F4 / Alt+Left | Open a linked script / go back |
| F7 | Check for errors and warnings |
| Ctrl+C / Ctrl+V | Copy or paste an item and everything inside it, even between scripts |
| Ctrl+D / Del | Duplicate / delete |
| Ctrl+R | Disable or enable the selection (**Rem**) |
| Alt+Up / Alt+Down | Move the selection up or down |
| F2 | Edit the selected item |
| F6 or Ctrl+1 / Ctrl+2 | Switch views or choose Tree / Blocks directly |
| F8 | Hide or show the command list. You can also drag panel dividers to resize them. |
| Ctrl+Enter / Esc | Focus a group / leave Focus in Blocks |
| Ctrl+Left / Ctrl+Right | Collapse / expand a branch. Add Shift for the whole view. |
| Up / Down, Left / Right in Blocks | Move between cards, fold or step into a card |
| Space / Enter in Blocks | Fold or unfold / edit |
| Ctrl+wheel or Ctrl+plus/minus | Zoom Blocks from 70% to 160%. Ctrl+0 resets the zoom. |

## Scripting reference

These notes cover the Windows Steam version of *Haegemonia: Legions of Iron* v1.10. The examples come from installed scripts under `Game_Inf/Levels`. The interpreter rules below come from static analysis of `Game.exe`. [Verification notes](#verification-notes)

### How conditions combine

Read conditions at the **same indentation** as alternatives (**OR**). A condition **one step deeper** adds a requirement (**AND**). If there are several tests under `A`, at least one of them must pass too: `A AND (B OR C)`.

For example, the closing group in `Episode1 earth1/Earth1_anim1.scp` can run in either of two ways:

```text
IF    GetTimer("anim1") > 36                   The timer has passed 36
  AND Not IsMessageInPuffer("VC_1_1_8")       and the message has finished.
OR    not ^ANIMPLAY                           Or the animation is off.
```

If the animation is off, the group can run **without waiting for the timer**. The game checks alternatives in order and stops at the first one that passes. It skips the tests under a false condition. If no alternative passes, it skips the group's actions on that visit. If there are no active conditions, the group needs no test to pass.

Earlier Tools 1.2 builds displayed **AND** and **OR** backwards. The updated editor corrects the labels and preserves existing nesting.

**Editing XML:** put the `Condition` and the actions it controls in the same `Commands` group. **Insert → Condition block** [creates this structure](src/editing.inc). Don't add a `<Conditions>` wrapper. A literal `true` with no active tests beneath it makes that alternative pass regardless of the others. **F7** warns about this.

**Why does F7 say the game ignores my condition?** `Command` (singular) is one action. A test placed inside it has no effect. `Commands` (plural) is a group. To make the test work, put it beside the action in that group. Two `Message` actions in `episode2 m1.scp` already have ignored tests. ScpEditor warns about them and leaves them as written.

### Repetition and disabled branches

**Lifetime counts how many times an action can run.** It doesn't count seconds.

| Lifetime on an ordinary action | Result |
| --- | --- |
| `1` | Run once. This is the default for new actions. Use it to pay a one-time reward. |
| `3` | Run up to three times. Each execution uses one of the three. |
| `0` | Keep the action available whenever the game checks the group again. Use it for a `Set` that should keep updating a variable. |

Check the lifetime **on the action itself**. Repeating a group cannot bring back an action that has used up its runs. Two different groups can run on the same update. If the first changes a variable, the second can see the new value.

**Rem** means disabled. `Rem="1"` turns off the item and everything under it. `Rem="0"` leaves the item enabled unless a group above it is disabled. **Ctrl+R** switches between the two states.

### Parameters and expressions

Parameters are an action's settings. For example, `StartTimer` needs a name (`TimerID`) and a limit (`MaxValue`). Here's how those two fields look in the XML for `Earth1_anim1.scp`:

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

Press **Ctrl+T** to see where the open script starts, stops and checks timers. An active timer counts script updates. It can pause while the mission waits for a [called script](#linked-scripts-and-events).

**Timer stuck at zero?** `StartTimer` resets the count every time it runs. Check whether its **Lifetime** is `0`. If you want to start the timer once, use `1`.

- For elapsed time, `Earth1_anim1.scp` starts `"anim1"` with `MaxValue=0` and tests `GetTimer("anim1")=18`. A new timer with a zero maximum counts up without a limit.
- For a countdown, `RandomEvents/heroorganizer.scp` starts `"NEXTheroOCCURANCE"` with `MaxValue=random(1000,1300)` and tests `GetTimerRemaining("NEXTheroOCCURANCE")<2`. With a positive maximum, remaining time is the maximum minus elapsed time, floored at zero.
- **Action runs too early?** A missing timer returns `-1`, which also passes a check like `<2`. Start the timer before checking it.

### Select and Switch

**Select** checks objects one at a time. For example, open `Episode1 earth2/Earth_2.scp` and search for **1st attack fighters**. This block looks for a player squad that has flown farther from the Sun than Mars is:

| Field | Value | Meaning |
| --- | --- | --- |
| `SelectType` | `"Squad"` | Inspect squads. |
| `OwnerID` | `"Player"` | Restrict the selection to the player. |
| `EntityIDVariable` | `"SelectEntityID"` | Read the current ID as `$SelectEntityID`. |
| `EntityNrVariable` | `"SelectItemNr"` | Read the numeric output as `%SelectItemNr`. |

The squad must be **more than 1,000 units** beyond Mars's distance from the Sun. A match sets `%ObjectiveFinished` to `1`. The first squad doesn't use up the actions inside `Select`. To control how often the whole search runs, set **Lifetime** on `Select` itself.

The installed scripts use `Squad`, `SpaceEntity`, `SolarSystem`, `Planet`, `JumpNode`, `Hero` and `Empire`. The native selector also checks for `Invention`. `Sun` could not be verified in this build. A new `Select` supplies the two output variables and `SelectType="Squad"`. Add a `SolarSystem` parameter only if you want to limit the selection to a specific system. Existing filters are preserved.

**Switch** chooses the first group whose conditions pass. Put a fallback group with no conditions last. In `RandomEvents/RANDOMEVENTS.scp`, the groups check different values of `%EventSelected`.

**Jump** sends an object through a wormhole. It doesn't jump to another part of the script.

### Linked scripts and events

Select a link and press **F4** to open it. **Alt+Left** takes you back. ScpEditor understands relative paths, `Game_Inf/Levels/...` paths and `.scp.xml` copies in a decoded levels folder. [Validation](src/review.inc) checks the destination files and warns if they're missing. An `Include` chain that leads back to itself blocks saving.

| Node | Behavior | Example |
| --- | --- | --- |
| `Include` | Loads the linked nodes into the current script tree. They use the current script context. | `Ep5m5.scp` includes `counterE5M5.scp` and `../randomevents/heroorganizer.scp`. |
| `CallScript` | Starts a child script and suspends the caller's normal processing, including its timer update, until the child finishes. | `Earth_1.scp` calls `Earth1_anim1.scp`. |
| `RunScript` | Launches a separate script without waiting for completion. | `heroorganizer.scp` launches both player and AI hero event scripts. |
| `Return` | Ends the current script. Use it for an explicit exit, including from a called script. | `Earth1_anim1.scp` contains a `Return`. |

**Events** tell the game what to do when something happens. For example, `OnDeath` responds to an object's destruction and `OnDestinationReached` responds to its arrival. ScpEditor puts events at the top level under `Script`, even if you have a group selected. All 214 events in the original survey were there.

## Command catalog

**Actions do things. Expressions give you a value or answer a question.** For example, `AddMoney` gives credits, while `GetMoney()` tells you how many credits an empire has. Insert an action as a card. Use an expression in a condition or a field, and fill in any arguments it needs.

The lists include names from disabled parts of the installed scripts. Names are grouped without regard to capitalization.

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

## Format support

- **Packed `.scp`:** the first four bytes give the uncompressed length in little-endian order. The rest is a zlib stream. The [codec](src/inflate.cpp) checks the length, compressed data and Adler-32 checksum.
- **Text `.scp` and `.xml`:** ScpEditor opens both. Steam's level and include loaders look for `<script>` in the first eight bytes, ignoring case. A declaration, byte order mark or leading space can make the game treat text as packed data. Save the mission and each linked file as packed SCP for the game.
- **XML:** the [parser](src/model.cpp) requires a single `Script` root, matching tags and valid control characters. It preserves comments, CDATA and mixed text in untouched content. Limits: 32 MiB uncompressed, 128 levels and 200,000 elements.
- **Saving:** ScpEditor verifies a temporary file in the destination folder before replacing the original. It creates no `.bak` files. If saving fails, the document stays open. Undo keeps the last 100 snapshots.

## Build

If you downloaded `scpeditor.exe`, you can run it directly. To build from [source](src/) with w64devkit, run `.\tools\script\build.bat local` from the workspace root. The result is `tools\bin\scpeditor.exe`. See [tests/](tests/) for operation and UI checks.

For automatic installation, put the game folder on the first line of `tools\script\deploy.local.txt`. Close the editor and run `.\tools\script\build.bat` without `local`. The build installs and verifies `scpeditor.exe` in that folder. Remove the configuration file to disable automatic installation.
