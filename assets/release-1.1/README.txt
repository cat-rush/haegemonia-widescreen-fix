Haegemonia: Legions of Iron | Widescreen Fix 1.1 by .Nx
Build: 1.1-v90-stable | Windows | Steam v1.10 (32-bit game)

Play in 16:9 at 1920x1080, 2560x1440 or 3840x2160 with higher-resolution
fonts, adjusted interface and mouse targeting, and up to seven skirmish AIs.

Highlights in 1.1
-----------------
- Restores campaign ship and hero names in English, German, French,
  Italian and Spanish. Setup fills missing entries from 116 name keys
  and preserves existing translations. Some names are reconstructed
  from the Russian edition.
- New 1024x1024 Star-Loop.dds and corrected background star rendering
  when portraits and message panels appear.
- Restored flare and lens ghost fading behind objects.
- Improved hover labels, top-panel clicks, planet selection and moon icons.
- The main menu displays the exact installed mod build.

Compatibility and languages
---------------------------
For Steam Legions of Iron v1.10 on Windows. The Russian 1.07 edition and
The Solon Heritage are not supported by this release.

Setup detects the active Steam language, preferring the installed language
over a pending change. It patches only that language's campaign names.
It does not change the game's language or translate the interface or audio.
English names were verified in gameplay. German, French, Italian and Spanish
passed simulated installer tests; their actual Steam builds and gameplay
have not yet been verified. Setup checks Game.exe and Bink for all languages.

Choose ONE installation method. For installation and removal without
PowerShell, follow MANUAL.txt. The five editors and utilities are available
separately in Haegemonia-Modding-Tools-1.1.zip.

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
   Manage > Browse local files. Check the displayed campaign language
   and destination before confirming with Y. If detection is ambiguous,
   type the active language from the list.

   Setup checks the Steam build, original Bink library and package files.
   It saves affected files under Nx-Widescreen-1.1-Backup in the game
   folder. Keep this backup. On first install it makes bink_orig.dll
   from the original Bink DLL. Upgrades keep the existing original.

   Setup replaces the local D3D8 wrapper with d3d8to9 and moves the
   local D3D9, D3DImm, DDraw and dgVoodoo files out of use. This also
   affects other mods using those filenames. It installs the release INI,
   fonts, menu, message assets, Star-Loop.dds and skirmish configuration.

3. Launch the game. Look for "widescreen-fix 1.1-v90-stable by .Nx"
   beside the game's version. Select your 16:9 resolution in Options.

Settings
--------
To switch languages later, uninstall the mod first, change the language
in Steam, wait for the download, then install again. Only the selected
language's GameText patch file is modified.

Edit hghook.ini next to Game.exe while the game is closed. Restart to apply.
Keep the supplied settings for the release defaults. RotationBoost=3.2 and
RotationSens=0.025 control camera response. OverlappingLabels=0 makes map
labels avoid one another. Flare restoration and the build label are built in.
For vanilla skirmish setup, set QoLFeaturesEnabled=0 AND restore your
original Inf\Prism\Start.inf. The included Start.inf enables choices 0-7.

Automatic uninstall (Install.bat users only)
--------------------------------------------
Close the game. Double-click Uninstall.bat in the extracted folder.
Confirm the same game directory and type Y. This restores the exact files
present before setup, including previous mods and dgVoodoo if present.
Files added by setup are removed. Later edits to managed files are saved
under Nx-Saved-Changes-* in the game folder. Saves are not part of setup.

If setup was interrupted after creating the backup, run Uninstall.bat
before retrying. Do not delete the backup or install a second copy over it.

Credits
-------
Widescreen Fix by .Nx. See LICENSE.txt for scope. Game content
belongs to its respective owners. Requires an owned copy of the game.
d3d8to9 v1.16.0 by Patrick Mours: https://github.com/crosire/d3d8to9
See D3D8TO9-LICENSE.txt.
