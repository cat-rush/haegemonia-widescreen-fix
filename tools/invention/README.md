# Invention Editor

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/)

Run `inventioneditor.exe` next to `Game.exe`. It opens `Game_Inf\Inventions` automatically. **Open folder** accepts the game directory, `Game_Inf` or a folder containing the tables. Drop a table on the window or pass it on the command line to filter the catalog to that file. Other tables in the folder stay available for links and searches.

## Backups and sharing a mod

**Back up `Game_Inf\Inventions` before editing.** Keep the backup outside the game folder. Saving in place replaces files without creating a backup.

1. To keep the installed tables intact, use **Export copy** to create a working copy in an empty folder, then **Open folder** on that copy. Export by itself does not switch folders.
2. Create or edit inventions. Changes to **Table name** and **Table description** also set the corresponding game fields. In **Text**, replace a `#i…#` key with plain text for just that invention. Set **Short name** separately. **Restore text** returns the selected entry to its recorded original text and keys. You can undo this before saving.
3. Save the working copy, or export your current edits to an empty `Inventions` folder with **Ctrl+Shift+S**. Zip and share the **whole folder**. The recipient should back up their own `Game_Inf\Inventions` before replacing it. This is a full table set, so it can replace other invention mods.

> **For modders:** The `.txt` tables contain `#iNXI_…#` references. Custom strings live in one native dictionary, `InventionText.lng`, in the same folder. Vanilla LOI needs a **one-time registration** of that file on each installation. No hook or replacement language pack is required.

### Install and remove a shared folder

1. Close the game. Back up your `Game_Inf\Inventions` folder, then put the shared folder in its place, including `InventionText.lng`.
2. Open the installed folder in Invention Editor. At the right end of the toolbar, red **Not registered** means you should click **Register mod text table** and confirm. Green **Registered** means the game already has the link. Saving custom text in the installed folder also offers registration.
3. Start the game. Each installation uses its own `Game_Inf\GameText\GameTexts.inf`. Never distribute your own manifest over someone else's. The editor makes `GameTexts.inf.invention.bak` before its first update, retains existing list entries and registers the same file for all languages. Existing language dictionaries stay intact.
4. **Before deleting the dictionary**, click **Unregister mod text table** and confirm removal. Then restore the original invention folder. A manifest pointing at a missing file can prevent startup.

Use **Text** to edit the resolved name, short name or description. The generated link appears below each edited field. If translating by hand, edit only the line below each `[NXI_…]` key in `InventionText.lng` and restart the game. Keep Windows-1252 encoding, CRLF line endings and the `**` restoration header. Use one line per string without tabs, brackets, `**` or `#` markup. New or changed plain text is shared across languages; unchanged stock references still use the selected language. Old five-column `InventionText.tsv` folders convert on save or export. Keep a backup of the old folder. The game does not need the TSV.

The original Steam manifest and all nine language lists were checked offline. A player confirmed that custom text displays in-game.

## New invention

Click **New invention...** or press **Ctrl+N**. Choose the destination table, enter an ID and name, then click **Create**. The editor suggests an unused ID and checks it against all loaded tables, ignoring case. You can create a record even when the current filter has no matches.

The new entry starts with 100 RP, capacity and research price, all three races set to `YES`, player visibility `YES` and status `Not productable`. The name initializes the short and full game text fields. Saving creates dictionary links for them. Set the area, requirements, pods and effects as appropriate. **Ctrl+Z** can undo creation. Saving places the new row after the table’s last invention, before any trailing totals. New IDs have been tested in the editor only.

## Modifier picker

[Filterable list of 272 modifier names](modifiers.csv)

On **Effects**, search by name and drag a row into the modifier box. You can also double-click, press **Enter** or use **Add**. Type over the selected `0` to set the value. Adding an existing key selects its value instead of duplicating it. The editor separates assignments with semicolons, for example `POPULATION_GROWTH=20; MAX_POPULATION=40; MAX_MORALE=-5` from `Bio_adv07`.

- **Stock values** are examples from the original Steam inventions, not limits. The list is embedded in the editor.
- **Amber — Untested** means there is no stock invention example. **Untested (INF)** denotes names used elsewhere, such as hero skills, environmental effects and spy missions. Their effects on inventions are unverified.
- **Gray — Reserved** marks `DUMMY_MODIFIER`. It is listed for reference and cannot be inserted from the picker.

## Editing

Gray **No mod text** is normal when there are no custom entries to register. You can browse and change stats without setting up a dictionary. To edit a name or description, select an invention and open the **Text** tab.

1. Press **Ctrl+F** and type a name, ID, modifier or other cell value. Each search word must occur somewhere in the entry, its table name or the English name/description preview. Filter by table, race (a populated race cell) and production status. Click a column header to sort the view.
2. Select an entry. On **Overview**, edit research costs, race access, player visibility and production values. RP, capacity and price are separate fields. Empty, `0` and `AUTO` are distinct. Type an exact value or use a drop-down.
3. On **Links**, choose a prerequisite by ID. Click **Go** to follow one, or double-click a dependent below. **Back** returns to the previous entry. **Effects** edits pods and modifier expressions; let long lines wrap. **Stats** uses the current table's own column names.
4. **Text** edits folder-local text, remarks and localization keys. English previews use the first line of matching entries in `GAMETEXT_E.txt`, `GAMETEXT_NEW_E.txt` and `GAMETEXT_PATCH_E.txt` when available. The editor never writes those dictionaries.
5. **Duplicate** creates a copy by its source row with a unique starting ID. Review the inherited keys, product base and requirements. Renaming or deleting an ID does not update other tables, scripts, AI profiles or assets automatically. The engine's handling of new IDs is unverified.

Edits stay in memory across entries and tabs. **Edited only** filters the list; **Changes** includes deletions. Double-click a review item to go to its entry. **Validate** checks IDs, references, cycles and changed cell formats. The original Steam files produce **three warnings**: two different `Sh_bas20` entries and `Sh_adv11`'s ambiguous requirement. Both entries are kept. Warnings allow saving; errors block it.

**Save changes** verifies temporary files and checks for outside edits to the modified tables and local text file. Replacement is per file; if a later replacement fails, check the reported count before reloading. Successful saves reset undo history. Spreadsheet summary rows are preserved as-is, not recalculated.

| Shortcut | Action |
| --- | --- |
| Ctrl+O, Ctrl+F | Open folder, focus search |
| Ctrl+N | Create an invention |
| Ctrl+Tab, Ctrl+Shift+Tab | Next or previous inspector tab |
| Ctrl+D, Delete in the list | Duplicate, delete |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Alt+Left | Return after following a link |
| F7 | Validate all loaded tables |
| Ctrl+S, Ctrl+Shift+S | Review and save, export copy |

## Build and check

From the workspace root, run `.\tools\invention\build.bat` with w64devkit. Output: `tools\bin\inventioneditor.exe`. The first line of `tools\invention\deploy.local.txt` selects the game folder for automatic installation and byte verification. Pass `local` to build without installing. The standalone Win32 executable opens at 1440 × 900, capped to the desktop, with the Windows message font.

The checks use the original English Steam dataset and make edits on temporary copies. The UI check takes an optional existing second folder for screenshots.

```powershell
$tables = 'C:\Program Files (x86)\Steam\steamapps\common\Haegemonia Legions of Iron\Game_Inf\Inventions'
.\tools\invention\tests\check.bat $tables
python .\tools\invention\tests\ui_test.py $tables
```
