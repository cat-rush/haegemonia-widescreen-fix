Haegemonia: Legions of Iron | Widescreen Fix 1.1 by .Nx

> The text in this README was written by AI.

Build: 1.1-v140-stable | Windows | Steam v1.10 (32-bit game)

Play in 16:9 at 1920x1080, 2560x1440 or 3840x2160 with higher-resolution
fonts, adjusted interface and mouse targeting, and up to seven skirmish AIs.

What's in 1.1
-------------
- Replaces the bundled dgVoodoo graphics layer with d3d8to9. This fixes
  ships appearing partly transparent after production. Setup also backs
  up and removes the old local D3D9 wrapper so it cannot load underneath.
- DirectSound errors no longer have to end the session. The game can
  start without audio if initialization fails and continue playing if
  audio is lost. Certain harmless pause and restart errors keep sound on.
- Restores flare occlusion. Sun, engine and station flares and their lens
  reflections fade when another object blocks the light source.
- Skips invalid effect events that could cause a random crash.
- Restores 115 campaign ship and hero name entries collected from English
  1.0 by FraktalTMG. The Episode 5 merchant (JAPAN_1056) uses "Lambada"
  from the Russian edition until its original name is confirmed.
- New 1024x1024 Star-Loop.dds and corrected background star rendering
  when portraits and message panels appear. For the original background
  appearance, restore GFX\Textures\Star-Loop.dds from the backup.
- Corrects hover labels and top-panel click areas. Planet selection and
  moon icons stay aligned, including before the first hover.
- Planet production numbers stay in place when messages arrive. Tooltips
  at the bottom right no longer trigger a stray version label.
- The main menu displays the installed build. Setup now verifies files,
  backs up existing mods and provides a matching uninstaller.

Compatibility and languages
---------------------------
For Steam Legions of Iron v1.10 on Windows. The Russian 1.07 edition and
The Solon Heritage are not supported by this release.

English, German, French, Italian and Spanish use the same proper names.
Setup installs MISSING.txt and gametexts.inf under Game_Inf\GameText.
It leaves the language-specific files alone. Steam language builds have
not all been tested in gameplay. Setup checks Game.exe and Bink.

Upgrading from the earlier 1.1 ZIP? Close the game and run Uninstall.bat
first. This package can also restore earlier installer backups. If you
installed manually, undo that installation first (see MANUAL.txt). Extract
the new ZIP into a fresh directory. Save your custom INI before upgrading;
setup installs the release defaults.

Choose ONE installation method. For installation and removal without
PowerShell, follow MANUAL.txt. The editors and utilities are available
separately in tools-1.2.zip.

Automatic installation
----------------------
1. Select the game language in Steam (Library > Haegemonia > Properties
   > General > Language). Wait for the download to finish. Close the game.
   Extract the complete ZIP into its own folder. Keep it for uninstalling.
   Do not copy Payload over the game first.
   Setup uses Windows PowerShell 5.1. If Windows blocks the script, verify
   the download, right-click the ZIP, select Properties > Unblock (if
   available), then extract again.

2. Double-click Install.bat. Press Enter to accept the detected folder,
   or paste the folder containing Game.exe. Find it in Steam under
   Manage > Browse local files. Confirm the destination with Y. If setup
   reports a custom manifest or duplicate entries, see MANUAL.txt.

   Setup checks the Steam build, original Bink library and package files.
   It saves affected files under Nx-Widescreen-1.1-Backup in the game
   folder. Keep this backup. On first install it makes bink_orig.dll
   from the original Bink DLL. Upgrades keep the existing original.

   Setup replaces the local D3D8 wrapper with d3d8to9 and moves the
   local D3D9, D3DImm, DDraw and dgVoodoo files out of use. This also
   affects other mods using those filenames. It installs the release INI,
   fonts, menu, message assets, Star-Loop.dds and skirmish configuration.

3. Launch the game. Look for "widescreen-fix 1.1-v140-stable by .Nx"
   beside the game's version. Select your 16:9 resolution in Options.

Settings
--------
To switch languages later, uninstall the mod first, change the language
in Steam, wait for the download, then install again. Steam may replace
mod files.

Edit hghook.ini next to Game.exe while the game is closed. Restart to apply.
Camera, skirmish and starmap settings are independent under [QoL]:

  RotationSmoothEnabled=1     Set to 0 for original camera rotation.
  RotationBoost=3.2           Higher values settle faster (0.1 to 50).
  RotationSens=0.025          Lower values need more movement (0.025 to 4).
  AIPlayersExtensionEnabled=1 Allow up to seven skirmish AI opponents.
  OverlappingLabels=1         Set to 0 to keep starmap labels apart.

For vanilla skirmish setup, set AIPlayersExtensionEnabled=0 and restore
the original Inf\Prism\Start.inf. The camera and label controls still work.
Old [RotationSmooth] and [MapLabels] values and the old AI-only switch
QoLFeaturesEnabled are read when the corresponding new key is absent.
Flare restoration and the build label are built into the DLL.

Automatic uninstall (Install.bat users only)
--------------------------------------------
Close the game. Double-click Uninstall.bat in the extracted folder.
Confirm the same game directory and type Y. This restores the exact files
present before setup, including previous mods and dgVoodoo if present.
Files added by setup are removed. Later edits to managed files are saved
under Nx-Saved-Changes-* in the game folder. Saves are not part of setup.

If setup was interrupted after creating the backup, run Uninstall.bat
before retrying. Do not delete the backup or install a second copy over it.
Never delete MISSING.txt while gametexts.inf references it. A missing
table can stop the game from starting.

Credits
-------
FraktalTMG (Fraktal): hand-recovered campaign names and the shared
GameText manifest. Based on Haegemonia String Table Fixes, revision
83fcc68, with the additional JAPAN_1056 fallback by .Nx.
https://github.com/FraktalTMG/haegemonia-string-table-fixes
The project MIT license does not cover this third-party contribution.

Widescreen Fix by .Nx. See LICENSE.txt for scope. Game content
belongs to its respective owners. Requires an owned copy of the game.
d3d8to9 v1.16.0 by Patrick Mours: https://github.com/crosire/d3d8to9
See D3D8TO9-LICENSE.txt.
