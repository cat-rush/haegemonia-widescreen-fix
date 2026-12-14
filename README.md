# Haegemonia: Legions of Iron — Widescreen Fix

Play the **Windows Steam edition of Haegemonia: Legions of Iron** in 16:9 at 1920×1080, 2560×1440 or 3840×2160. The fix widens the view while keeping the interface, text and mouse targets in proportion.

**Source: 1.1-v103-stable** · [release-1.1](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/v1.1) · [Installation](assets/release-1.1/README.txt) · [Manual setup and removal](assets/release-1.1/MANUAL.txt) · [tools-1.1](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/tools-1.1)

![Haegemonia running with the widescreen fix](screenshots/Game_20F88KtIcN.jpg)

## What's in 1.1

- **Interface:** higher-resolution fonts, corrected hover labels, aligned panel controls and more accurate planet and moon selection.
- **Graphics:** d3d8to9 replaces dgVoodoo to fix semi-transparent ships. Flares now fade behind objects. A new star texture (Star-Loop.dds) and rendering fix address the background changing scale when messages open (required for d3d8to9 pipeline). Note that new texture changes game visual appearance making space backgrounds cleaner, so you need to restore old texture from the backup for full vanilla experience.
- **Campaign:** [FraktalTMG](https://github.com/FraktalTMG/haegemonia-string-table-fixes) recovered 115 name entries from English 1.0 that are missing in Steam game.
- **Controls and skirmish:** adjustable camera response and sensitivity, optional overlapping map labels, and up to seven AI opponents on suitable maps.
- **Sound:** fallback handling for DirectSound errors that could interrupt a session.

[More screenshots](screenshots/)

## Install or upgrade

Download **[release-1.1.zip](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/v1.1/release-1.1.zip)**. GitHub's automatic source archives lack the packaged DLLs and game assets.

1. Extract the mod ZIP into its own folder. Run `Install.bat` and confirm the game directory. Setup saves the files it replaces, including local dgVoodoo components, in `Nx-Widescreen-1.1-Backup` beside `Game.exe`.
2. Launch the game and select your resolution. The main menu shows `widescreen-fix 1.1-v103-stable by .Nx` next to the game's version.

**To remove the mod**, close the game and run `Uninstall.bat` from the extracted package. Keep the backup folder until removal. Uninstall before changing languages or reinstalling. If you prefer to copy files yourself, use the [manual guide](assets/release-1.1/MANUAL.txt) for both installation and removal.

### Compatibility and languages

The target is **Steam v1.10 for Windows**. Setup checks the executable and original Bink library. This build doesn't support the Russian 1.07 executable or *The Solon Heritage*.

English, French, German, Italian and Spanish share the same campaign proper names. The game loads `MISSING.txt` through `Game_Inf/GameText/gametexts.inf`. Setup leaves language-specific files alone and stops on conflicting name patches. **Restore the previous manifest before removing the shared table** or the game can fail to start. Gameplay with this package has not been verified across all Steam languages.

## Settings

Edit `[QoL]` in [hghook.ini](hghook.ini) beside `Game.exe` with the game closed. Restart to apply changes. Camera, AI and label settings work independently.

| Setting | Default | Effect |
| --- | --- | --- |
| `RotationSmoothEnabled` | `1` | Set to `0` for original rotation. Boost and sensitivity apply when enabled. |
| `RotationBoost` | `3.2` | Higher values make the camera settle faster. |
| `RotationSens` | `0.025` | Lower values require more mouse movement to rotate. |
| `AIPlayersExtensionEnabled` | `1` | Allows up to seven AI opponents. For the original setup, set `0` and restore the original `Inf\Prism\Start.inf`. |
| `OverlappingLabels` | `1` | Set to `0` to have map labels avoid each other. |

Upgrading? Save your custom INI first. The DLL still reads `[RotationSmooth]`, `[MapLabels]` and the old AI-only `QoLFeaturesEnabled` when the corresponding new key is absent. New `[QoL]` values take priority.

Flare restoration and the build label are built into the DLL.

## Tools

The [tools-1.1 package](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/tools-1.1) is independent of the widescreen fix. Keep the map editor and INF converter in the same folder. Back up your game data before saving changes.

| Tool | Purpose |
| --- | --- |
| [Script editor](tools/script/) | Edit mission trees, events and packed `.scp` scripts. |
| [Map editor](tools/map/) | Create, edit and validate `level.inf` maps. |
| [Invention editor](tools/invention/) | Edit inventions, the tech tree and associated text. |
| [Font editor](tools/font/) | Edit `.chr` glyphs and build font atlases. |
| [INF converter](tools/inf/) | Inspect and convert binary and text INF data. |

## Build from source

Install [w64devkit](https://github.com/skeeto/w64devkit) with 32-bit GCC support in `C:\w64devkit` or add its `bin` folder to `PATH`. From the project root in PowerShell:

```powershell
.\build.bat check    # Compile and link the hook without keeping a DLL
.\build.bat          # Build binkw32.dll in the project root
.\tools\build.bat    # Build all five applications into tools\bin
```

[hghook.c](hghook.c) implements the fix. The 32-bit proxy uses `proxy.def`, `stubs.inc` and `resolve.inc` to forward video calls to the game's original Bink library. Builds are local. For a full installation, use the matching release package; the installer source expects its packaged `Payload` directory.

See the [technical reference](DECOMPILE.md), [map format](MAP_SUBPROJECT.md), [scripting guide](SCRIPTING_REFERENCE.md) and [shared campaign names](assets/release-1.1/Payload/Game_Inf/GameText/MISSING.txt).

## Credits and license

**FraktalTMG (Fraktal)** collected the original English names by hand and developed the shared string-table fix. This release incorporates [Haegemonia String Table Fixes](https://github.com/FraktalTMG/haegemonia-string-table-fixes/tree/83fcc68f72b173db39e1f7cfa52ff73145b7dc25) with an additional fallback for `JAPAN_1056`. Third-party contributions are separate from the project's MIT license.

Unofficial mod by **.Nx**, developed with AI assistance. Project code and documentation are covered by the [MIT license](LICENSE). Game content belongs to its respective owners. The graphics wrapper is [d3d8to9](https://github.com/crosire/d3d8to9) by Patrick Mours ([license](assets/release-1.1/D3D8TO9-LICENSE.txt)).
