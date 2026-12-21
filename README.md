# Haegemonia: Legions of Iron — Widescreen Fix 1.2

See more of the battlefield without stretching the HUD. Widescreen Fix 1.2 supports **Steam, GOG and Russian 1.07** on Windows, with 27 resolutions across 4:3, 16:9 and 16:10.

**[Download release-1.2.zip](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/v1.2/release-1.2.zip)** · [SHA-256](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/v1.2/release-1.2.zip.sha256) · [Release notes](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/v1.2) · [Manual](MANUAL.txt) · [Settings](hghook.ini)

<a href="https://raw.githubusercontent.com/cat-rush/haegemonia-widescreen-fix/main/screenshots/vid.mp4">
  <img src="screenshots/gameplay.webp" width="100%" alt="A fleet exchanges fire as the camera swings past a planet and into the sunlight. Open the full gameplay video.">
</a>

**[▶ Full video with sound](https://raw.githubusercontent.com/cat-rush/haegemonia-widescreen-fix/main/screenshots/vid.mp4)** · [Screenshots](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/screenshots) · [Resolution picker](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/main/screenshots/HG_20261221_040212_536_00.jpg) · [Graphics menu](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/main/screenshots/HG_20261221_040216_142_00.jpg)

## Install or upgrade

**Upgrading on Steam?** Back up your saves and any custom changes outside the game folder. In your Steam Library, right-click Haegemonia and select **Properties → Installed Files → Verify integrity of game files**. Wait for Steam to finish before installing 1.2.

1. Close the game and launcher. Extract the download above into its own folder outside the game. GitHub’s automatic source archives lack the installer and built Fix DLL.
2. Run `Install.bat` and enter the folder containing `Game.exe` on Steam (**Manage → Browse local files**) or `Hgm.exe` on GOG and Russian 1.07. Install separately in each game folder.
3. Look for **widescreen-fix v1.2 by .Nx** on the main menu. Choose a resolution in **Options → Graphics** (Russian: **Настройки/файлы → Графика**).

**Removal:** Keep the extracted package and `Nx-Fix-1.2-Backup`. Close the game and run the matching `Restore.bat` before reinstalling or changing languages. It keeps your `hghook.ini`.

**DLL-only setup:** Back up and move existing local Direct3D wrappers out of the game folder, then copy `d3d8.dll` and `d3d8to9.dll` from `Payload` beside the game executable. See the [manual](MANUAL.txt) for supported executable hashes, optional visuals and removal. *The Solon Heritage* is unsupported.

## What changes in the game

| Feature | What to try |
| --- | --- |
| Display | Choose a resolution from 800×600 to 3840×2400, including 4K UHD. Borderless mode preserves the aspect ratio, and your choice survives Alt+F4. |
| Interface | Select planets and moons more precisely. Hover labels and clickable areas line up with the panels. |
| Rendering | Adjust anti-aliasing, filtering, shadows, reflections, atmospheres and bloom in **Options → Graphics**. The d3d8to9 renderer fixes semi-transparent ships. |
| Camera | Tune rotation speed and sensitivity. Press **F11** to hide or restore the HUD while the camera follows a unit. |
| Screenshots | Press **F10** to save a JPEG in the game's `Screenshots` folder. |
| Stability | The game can continue after audio errors, skip invalid effects and clean up lobby transfers that have no recipients. |

The package includes a cleaner 1024×1024 star texture and corrected message window and portrait materials to prevent the background from zooming or flashing when a message opens.

- **Steam and GOG:** Western European fonts (Windows-1252), 116 restored campaign names and the classic CD logo unless a custom `Haegemonia.png` is present.
- **Russian 1.07:** Cyrillic fonts (Windows-1251) and translated graphics controls. The game keeps its own logo and text list.

The base Fix keeps the game's original rules. It does not install 1.1’s extra skirmish AI slots.

## Settings

Change effects during play in **Options → Graphics**. Restart after changing window mode or frame sync (Off, VSync or VRR). For finer control, close the game and edit [hghook.ini](hghook.ini) beside the executable. The first launch creates it if missing.

| Setting | Default | Effect |
| --- | --- | --- |
| `RotationBoost` | `3.2` | Higher values make the camera settle faster. |
| `RotationSens` | `0.04` | Lower values require more mouse movement to rotate. |
| `OverlappingLabels` | `1` | Set to `0` to have starmap labels avoid each other. |
| `ScreenshotKey` | `F10` | Choose a function key or set `0` to disable screenshots. |
| `FPSCap` | `300` | Set to `0` to remove the manual frame limit. |

## How the Fix works

**Keeping 3D panels on screen.** Some HUD buttons are 3D models. Moving them straight to the edge of a widescreen view can put them outside the engine's 4:3 visibility check before Direct3D ever sees them. [`my_ReadFile`](hghook.c#L966-L996) adjusts selected BMOD pivots in memory. At draw time, [`my_SetTransform`](hghook.c#L185-L241) applies the widescreen offsets to a copy of the matrix, leaving the engine's own matrix intact.

**Restoring flare occlusion on Steam.** The Steam executable returns early in the 32-bit visibility check. The GOG executable still compares and clears the marker pixel. [`patch_occ_compute`](hghook.c#L1622-L1627) restores that step on Steam so a planet can block the sun's flare and its lens reflections.

**Keeping a session running after an audio error.** [SoundFix](hghook.c#L1093-L1137) lets audio continue after known harmless DirectSound errors during channel teardown or restart. If the device fails, the game can continue without sound. Separately, [EffectGuard](hghook.c#L1288-L1352) skips stale effect objects during frame updates.

**Keeping the starfield in place.** The sky uses two sets of texture coordinates: one for the background and another for the repeating stars. [`install_star_uv`](hghook.c#L560-L589) creates a Direct3D vertex shader 1.1 during device setup. The [`star_draw` path](hghook.c#L477-L558) uses it for matching sky geometry, passes both sets through d3d8to9 and restores the previous rendering state.

## Tools

The [tools-1.2 package](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/tools-1.2) is independent of the widescreen fix. [Download the five applications](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/tools-1.2/tools-1.2.zip) or [build from source](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/main/tools/README.md). Keep the map editor and INF converter in the same folder. Back up your game data before saving changes.

| Tool | Purpose |
| --- | --- |
| [Script editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/script/) | Edit mission scripts in Tree or Blocks view and save packed `.scp` files. |
| [Map editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/map/) | Create and validate `level.inf` maps and export portable map folders. |
| [Invention editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/invention/) | Edit invention tables, prerequisites, effects and custom text. |
| [Font editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/font/) | Edit `.chr` glyphs and build font atlases. |
| [INF converter](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/inf/) | Inspect and convert binary and text INF data. |

## Build the core

Install [w64devkit](https://github.com/skeeto/w64devkit) with 32-bit GCC support in `C:\w64devkit` or add its `bin` folder to `PATH`. From the project root in PowerShell:

```powershell
.\build.bat check    # Compile and link without keeping build outputs
.\build.bat          # Produce d3d8.dll and d3d8to9.dll
```

The [core](hghook.c) uses D3DCompiler 47 to embed shaders. The [extension interface](nxremaster.h) is public. Nx Remaster is a separate, closed-source expansion, neither included nor required.

## Credits and license

Unofficial mod by **.Nx**, developed with AI assistance. The Fix core is [MIT licensed](LICENSE.txt). Game content belongs to its respective owners. [d3d8to9](https://github.com/crosire/d3d8to9) is by Patrick Mours ([license](vendor/d3d8to9/LICENSE.txt)). The package includes the SIL Open Font License for Exo and Exo 2 glyphs.

**FraktalTMG (Fraktal)** collected 115 original English campaign names by hand and developed [Haegemonia String Table Fixes](https://github.com/FraktalTMG/haegemonia-string-table-fixes/tree/83fcc68f72b173db39e1f7cfa52ff73145b7dc25). The shared table includes an additional fallback for `JAPAN_1056`.
