# Map editor

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/)

Build with `.\tools\map\build.bat` from the workspace root. Launch `tools\bin\mapeditor.exe`. Build the [INF converter](../inf/README.md) too for binary levels. The tools-1.2 build opens a temporary decoded copy and asks for a text destination on first save.

For automatic installation, put the absolute game directory on the first line of `tools\map\deploy.local.txt` without quotes. Both the map and all-tools builds then verify and install `mapeditor.exe` after compilation. Use `.\tools\map\build.bat local` to skip installation once, or remove the local settings file to disable it.

Choose **File → New map** (Ctrl+N) for General settings or **File → Open** (Ctrl+O) to load `level.inf`. Drag empty space to pan while keeping the current selection, or click empty space to inspect the system. Check jump routes and validate before deploying. Warnings allow you to continue; errors block saving and deployment. The editor uses the installation beside the executable if it contains `Game_Inf\Levels`, otherwise the default Steam folder.

The editor remembers its window position, normal size and maximized state in `%LOCALAPPDATA%\Haegemonia\MapEditor.ini`. Closing while minimized reopens the window visibly.

## Share a map folder

1. Open **General settings**, enter a map name and a single-line English description, then apply. Use plain ASCII without `#` or double quotes. The editor saves the description as a quoted `MultiPlayerDesc` in `level.inf`.
2. Keep the actual `.scp` and `.grd` files next to your working `level.inf`. Choose **File → Export portable folder** and select a parent directory. Check the copy list. Missing assets can fall back to Friends templates; those do not reproduce a custom script's logic.
3. Share the whole `Level Multiplayer <name>` folder. Recipients place it under `Game_Inf\Levels`. Portable export creates a new folder; **Deploy to game (map folder only)** targets the installed Levels directory. Both leave shared GameText files alone. The [Steam code path](../../DECOMPILE.md#maps-and-scripts) supports testing literal descriptions; their display still needs an in-game check.

**Optional authoring file:** put `MapText.txt` beside your source `level.inf`. For example:

```text
[MY_DESC]
Three starting worlds, two routes to the central system.
[CAPITAL]
New Dawn
```

Use `MultiPlayerDesc="#iMY_DESC#"` and `[Name]` entries such as `english="#iCAPITAL#"` in the source. Export resolves matching whole values in the description, name fields and `OrbitsAround` into quoted literals in the output. The editor reads this file; recipients do not need a sidecar loader. Unmatched name keys remain references to installed text. This does not translate keys embedded in a packed script.

**Deploy with shared GameText (EN + DE)** is the explicit option for language-dependent descriptions. Translation drafts travel in ASCII editor comments. Custom descriptions get separate keys; check the preview before updating installed language tables.

## Editing

- **General settings:** check up to eight playable empires; edit names, teams, races, money and colors. When creating a map, name the first system. Each checked empire gets one home planet. Leave Script blank to use the map name with `.scp`. In an existing map, unchecking an empire keeps its definition and possessions.
- **Systems:** add, rename, duplicate or delete systems. Renaming keeps entity IDs stable for scripts. Duplicates start without jump routes. Deleting a system removes its external endpoints. Each operation is undoable.
- **Draft system:** each new draft opens with a fresh seed and suggested counts. Choose open orbits, an offset arc, an outer belt, or let the seed pick. **Reroll** keeps your constraints and any name you typed. **Preview** and **Add system** use the same seed. To replay a draft, reuse the seed and all settings. The radius band is relative to the sun; positions shown in the list are absolute. Mines and wrecks form small groups with a few isolated finds. Rings share their planet's position. Impossible constraints leave the map unchanged.
- **Fields (0–8):** choose large microasteroid clouds, curved asteroid belts or a mix. A field combines several dust patches and ordinary rocks, often around a mine or wreck. Up to two of the requested mines can lie inside each formation. Solid rocks respect minimum separation; overlapping dust is intentional. Zero fields disables asteroid formations.
- **Electric cloud:** Rare gives each draft a 15% chance of one `Cloud1` or `Nebulae` where space permits. Choose Off or force one type independently of asteroid fields. The preview reports the result. Field placement avoids planets and leaves extra clearance at player homes.
- **Names:** use **Random** beside a system name or **Roll** beside a planet or moon's English name. The [built-in name pool](src/names.inc) supports campaign numbering (`New Vale Prime`, `New Vale II`, `NVT I`), individual names, Firestorm numbering and themed names. **Auto names** picks a style per system. Changing the style leaves positions alone.
- **Planet size:** set **Diameter** on planets and moons. New and resized bodies omit `Scale`. Other objects such as stars and rings retain their scale. `OrbitsAround` uses the parent entity ID, so changing a label keeps the orbit intact.
- **Galaxy:** click two nodes and add a jump pair. Each connection has separate endpoints and its own curve, including parallel routes. Select a route to visit either end, rename both IDs, move B to a new target system or remove the pair. For an unpaired node, enter another free endpoint's ID and click **Apply IDs**, or select a target and click **Create return**. Orange marks systems outside the first system's network; red marks unresolved jumps.
- **Background:** the active system's `d.dds` appears beneath the canvas grid. Select the background entity under **Environment** and change **Base** to preview `Background1` through `Background13`. The image stays fixed while you move around. Missing textures fall back to the dark canvas.
- **Canvas orientation:** click **90° CW** at the bottom left to rotate the view clockwise around its center. Click again for the original orientation. Picking, placement, drag, pan and arrow keys follow the display. The inspector and saved map use world coordinates.
- **Markers:** units are owner-colored triangles. Ordinary asteroids are irregular rocks; mines have a gold rim and center dot. Dust patches have three-rock markers and tan shading. Electric clouds have a violet footprint and lightning symbol. Shading shows approximate stock field extents in XY.
- **Canvas and inspector:** scroll to zoom around the point under your cursor. Shift+wheel adjusts the selected entity's height. Zoom reads `1.00x` at 100 world units per pixel. Planet rings use Scale to set their distance outside the planet; click the rim to select a ring. Scroll long property lists, use numeric steppers and the RGB picker, or change planet type to refresh models.
- **Validate (F8):** double-click an issue to visit the section and property. **Balance:** compare populated worlds, starting money, population modifiers, mine capacity, salvage and nearest paired jump distance. Nearby resources count once per player within the chosen radius of any populated world in the same system. Script and lobby changes are not simulated.

- [tests/](tests/) contains the map round-trip and validation check.
- For the build steps, see the [tools index](../README.md).
