# Haegemonia: Legions of Iron — Widescreen Fix 1.2

Widescreen support for **Haegemonia: Legions of Iron** on Windows (Steam, GOG and Russian 1.07). The horizontal field of view expands with the aspect ratio. HUD elements, text and mouse hitboxes retain their original proportions.

**[Download release-1.2.zip](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/v1.2/release-1.2.zip)** · [SHA-256](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/v1.2/release-1.2.zip.sha256) · [Release notes](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/v1.2) · [Manual](MANUAL.txt) · [Settings](hghook.ini)

<a href="https://raw.githubusercontent.com/cat-rush/haegemonia-widescreen-fix/main/screenshots/vid.mp4">
  <img src="screenshots/gameplay.webp" width="100%" alt="Fleet battle near a planet in Haegemonia: Legions of Iron">
</a>

**[▶ Full video with sound](https://raw.githubusercontent.com/cat-rush/haegemonia-widescreen-fix/main/screenshots/vid.mp4)** · [Screenshots](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/screenshots) · [Graphics menu](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/main/screenshots/HG_20261221_040216_142_00.jpg)

## What's in 1.2

- **Display:** 27 resolutions from 800×600 to 3840×2400, grouped by aspect ratio (4:3, 16:9 and 16:10). Borderless mode preserves the aspect ratio when the render resolution differs from the desktop resolution. Applied resolutions persist after Alt+F4.
- **Interface:** Corrected positions for 3D corner panels, hover labels and mouse hitboxes. Planet and moon selection accounts for the widescreen projection. Font metrics scale with the resolution of each font atlas.
- **Rendering:** Direct3D 8 to Direct3D 9 translation through [d3d8to9](https://github.com/crosire/d3d8to9). The graphics menu includes 2× and 4× MSAA, up to 16× anisotropic filtering, self-shadows, ambient occlusion, ship reflections, planetary atmospheres and bloom.
- **Starfield and lighting:** A 1024×1024 `Star-Loop.dds` texture and corrected portrait and message window materials address starfield zoom and flashes during messages. Sun, engine and station flares fade with their lens reflections when the light source is obscured.
- **Camera and HUD:** Independent controls for rotation response, mouse sensitivity and starmap label overlap. **F10** saves a JPEG in `Screenshots`. **F11** toggles the HUD while retaining the current camera target.
- **Stability:** DirectSound error recovery, validation of effect objects during frame updates and a fix for pending save transfers with no recipients in multiplayer lobbies.

## Edition support

| Edition | Executable | Fonts and game data |
| --- | --- | --- |
| Steam | `Game.exe` | Windows-1252, original CD menu logo, 116 restored campaign names |
| GOG | `Hgm.exe` | Windows-1252, original CD menu logo, 116 restored campaign names |
| Russian 1.07 | `Hgm.exe` | Windows-1251, translated graphics controls, original logo and text tables |

The Steam and GOG versions share a single `MISSING.txt` table for campaign names. `gametexts.inf` references this table from all nine language lists. The language-specific text files remain intact.

The base Fix retains the original gameplay rules and skirmish limits. The additional AI slots from 1.1 are no longer included.

## Installation

[release-1.2.zip](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/v1.2/release-1.2.zip) includes `Install.bat` and `Restore.bat`. The installer identifies the edition by the executable’s SHA-256 checksum. The main menu displays `widescreen-fix v1.2 by .Nx` beside the game version. `proj_log.txt` records the exact build ID.

[Installation and upgrade instructions](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/v1.2) · [Manual installation and removal](MANUAL.txt)

## Settings

**Options → Graphics** contains the resolution, window mode, frame sync and rendering settings. Rendering effects update at runtime. Disabling advanced rendering preserves individual effect settings. Window mode and frame sync changes require a restart.

<a href="https://raw.githubusercontent.com/cat-rush/haegemonia-widescreen-fix/main/screenshots/HG_20261221_040212_536_00.jpg">
  <img src="screenshots/HG_20261221_040212_536_00.jpg" width="100%" alt="Resolution grid in Options → Graphics, grouped by 4:3, 16:9 and 16:10, with 3840×2160 highlighted">
</a>

[hghook.ini](hghook.ini) is stored beside the game executable. The first launch creates the file if absent.

| Section | Setting | Default | Function |
| --- | --- | --- | --- |
| `[Graphics]` | `SyncMode` | `0` | `0` off, `1` VSync, `2` variable refresh rate (VRR). |
| `[Graphics]` | `FPSCap` | `300` | Manual frame limit in FPS. `0` disables the manual limit. |
| `[Graphics]` | `ReflectionIntensity` | `0.75` | Ship reflection strength, from `0` to `1`. Disabling reflections preserves this value. |
| `[QoL]` | `RotationBoost` | `3.2` | Camera response speed. Higher values shorten the settling time. |
| `[QoL]` | `RotationSens` | `0.04` | Mouse sensitivity during camera rotation. |
| `[QoL]` | `OverlappingLabels` | `1` | Starmap label overlap. `0` enables collision avoidance between labels. |
| `[QoL]` | `ScreenshotKey` | `F10` | Screenshot shortcut (`F1`–`F12`, `0` disables capture). |

In [VRR mode](pacing.inc#L37-L41), the frame limit is 3 FPS below the detected refresh rate, or the manual cap if lower. For example, a 144 Hz display with the default `FPSCap=300` has an effective limit of 141 FPS.

## Technical notes

### 4:3 culling and perspective HUD

Several HUD panels are 3D models. A widescreen offset applied directly to a model pivot can place it outside the original 4:3 viewing frustum. The engine then discards the panel before issuing a draw call.

The `CreateFileA` and [`ReadFile`](hghook.c#L966-L996) hooks identify the relevant BMOD files and correct their reference pivots in memory. [`my_SetTransform`](hghook.c#L185-L241) applies aspect-ratio and depth corrections to a copy of the world matrix at draw time. The engine retains its original matrix for visibility checks. [Mouse hit testing](hghook.c#L4230-L4275) accounts for the final panel positions.

### Flare occlusion on Steam

In the 32-bit software buffer path, the Steam executable returns before testing the flare marker. The corresponding GOG routine checks each RGB channel against the expected range. A match sets the visibility flag and replaces the marker with a neighboring pixel. [`patch_occ_compute`](hghook.c#L1578-L1627) restores this part of the loop on Steam after verifying the instruction sequence. The GOG implementation runs unchanged.

### DirectSound and effect handling

[SoundFix](hghook.c#L1093-L1137) distinguishes channel teardown errors such as `E_HANDLE` from device failures. `DSERR_INVALIDCALL` is ignored specifically at the notification setup call during channel restart. In both cases audio remains active. Other fatal DirectSound errors disable audio while the simulation continues.

[EffectGuard](hghook.c#L1288-L1352) checks effect-event objects before the per-frame update and skips stale entries.

### Starfield rendering

The background sphere uses two sets of texture coordinates: `UV0` for the background tiles and `UV1` for the repeating star texture. [`install_star_uv`](hghook.c#L560-L589) creates a Direct3D vertex shader (VS 1.1) during device initialization. For matching sky geometry, the [`star_draw` rendering path](hghook.c#L477-L558) transforms the vertices with the current world, view and projection matrices and passes both UV sets through d3d8to9. The previous vertex format and shader constants are restored after the draw.

## Tools

The [tools-1.2 package](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/tag/tools-1.2) is independent of the widescreen fix. [tools-1.2.zip](https://github.com/cat-rush/haegemonia-widescreen-fix/releases/download/tools-1.2/tools-1.2.zip) · [Build instructions](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/main/tools/README.md)

| Tool | Purpose |
| --- | --- |
| [Script editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/script/) | Mission scripts in Tree and Blocks views, packed `.scp` output. |
| [Map editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/map/) | `level.inf` editing, validation and portable map folders. Requires the INF converter in the same folder. |
| [Invention editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/invention/) | Invention tables, prerequisites, effects and custom text. |
| [Font editor](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/font/) | `.chr` glyph editing and font atlas generation. |
| [INF converter](https://github.com/cat-rush/haegemonia-widescreen-fix/tree/main/tools/inf/) | Conversion between binary and text INF formats. |

## Build from source

The build requires [w64devkit](https://github.com/skeeto/w64devkit) with 32-bit GCC support in `C:\w64devkit` or on `PATH`. PowerShell commands from the project root:

```powershell
.\build.bat check    # Compile and link without keeping build outputs
.\build.bat          # Produce d3d8.dll and d3d8to9.dll
```

The [core](hghook.c) uses D3DCompiler 47 to embed shaders. The [extension interface](nxremaster.h) is public. Nx Remaster is a separate, closed-source expansion, neither included nor required.

## Credits and license

Unofficial mod by **.Nx**, developed with AI assistance. The Fix core is [MIT licensed](LICENSE.txt). Game content belongs to its respective owners. [d3d8to9](https://github.com/crosire/d3d8to9) is by Patrick Mours ([license](vendor/d3d8to9/LICENSE.txt)). The package includes the SIL Open Font License for Exo and Exo 2 glyphs.

**FraktalTMG (Fraktal)** collected 115 original English campaign names by hand and developed [Haegemonia String Table Fixes](https://github.com/FraktalTMG/haegemonia-string-table-fixes/tree/83fcc68f72b173db39e1f7cfa52ff73145b7dc25). The shared table includes an additional fallback for `JAPAN_1056`.
