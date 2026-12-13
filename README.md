# Haegemonia: Legions of Iron — Widescreen Fix

Play the **Windows Steam edition of Haegemonia: Legions of Iron** in 16:9 at 1920×1080, 2560×1440 or 3840×2160. The fix widens the view while keeping the interface, text and mouse targets in proportion.

**Source: 1.1-v90-stable** · [Releases](https://github.com/cat-rush/haegemonia-widescreen-fix/releases) · [Installation](assets/release-1.1/README.txt) · [Manual setup and removal](assets/release-1.1/MANUAL.txt) · [Modding tools](tools/README.md)

![Haegemonia running with the widescreen fix](screenshots/Game_20F88KtIcN.jpg)

## What's in 1.1

- **Interface:** higher-resolution fonts, corrected hover labels, aligned panel controls and more accurate planet and moon selection.
- **Graphics:** restored flare occlusion, a new star texture and a fix for the background changing scale when messages open.
- **Campaign:** 116 missing ship and hero name entries in each of five Steam languages. Some names were reconstructed from the Russian edition.
- **Controls and skirmish:** adjustable camera response and sensitivity, optional overlapping map labels, and up to seven AI opponents on suitable maps.
- **Sound:** fallback handling for DirectSound errors that could interrupt a session.

[More screenshots](screenshots/)

## Install or upgrade

Use the **Widescreen Fix** ZIP from [Releases](https://github.com/cat-rush/haegemonia-widescreen-fix/releases). Check the version on the download: the instructions below describe **1.1**. GitHub's automatic source archives lack the packaged DLLs and game assets.

1. In Steam, open **Properties → General → Language**. Let the download finish and close the game.
2. Extract the mod ZIP into its own folder. Run `Install.bat`, check the game folder and detected language, then confirm. Setup saves the files it replaces, including local dgVoodoo components, in `Nx-Widescreen-1.1-Backup` beside `Game.exe`.
3. Launch the game and select your resolution. The main menu shows `widescreen-fix 1.1-v90-stable by .Nx` next to the game's version.

**To remove the mod**, close the game and run `Uninstall.bat` from the extracted package. Keep the backup folder until removal. Uninstall before changing languages or reinstalling. If you prefer to copy files yourself, use the [manual guide](assets/release-1.1/MANUAL.txt) for both installation and removal.

### Compatibility and languages

The target is **Steam v1.10 for Windows**. Setup checks the executable and original Bink library. This build doesn't support the Russian 1.07 executable or *The Solon Heritage*.

Setup detects **English, French, German, Italian or Spanish** and adds missing names to the selected language's text table. It preserves existing translations. English campaign names were verified in gameplay. The other four languages passed simulated installer tests; their actual Steam builds and gameplay still need verification.

## Settings

Edit [hghook.ini](hghook.ini) beside `Game.exe` with the game closed. Restart to apply changes.

| Setting | Default | Effect |
| --- | --- | --- |
| `RotationBoost` | `3.2` | Higher values make the camera settle faster. |
| `RotationSens` | `0.025` | Lower values require more mouse movement to rotate. |
| `OverlappingLabels` | `1` | Set to `0` to have map labels avoid each other. |
| `QoLFeaturesEnabled` | `1` | Enables the expanded skirmish setup. For the original setup, set `0` and restore the original `Inf\Prism\Start.inf`. |

Flare restoration and the build label are built into the DLL.

## Modding tools

The **Modding Tools** package is independent of the widescreen fix. Keep the map editor and INF converter in the same folder. Back up your game data before saving changes.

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

See the [technical reference](DECOMPILE.md), [map format](MAP_SUBPROJECT.md), [scripting guide](SCRIPTING_REFERENCE.md) and [campaign name table](assets/release-1.1/CampaignNames.tsv).

## Credits and license

Unofficial mod by **.Nx**, developed with AI assistance. Project code and documentation are covered by the [MIT license](LICENSE). Game content belongs to its respective owners. The graphics wrapper is [d3d8to9](https://github.com/crosire/d3d8to9) by Patrick Mours ([license](assets/release-1.1/D3D8TO9-LICENSE.txt)).
