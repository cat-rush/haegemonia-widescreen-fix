# ScpEditor

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/) · [Scripting reference](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/tools-1.2/SCRIPTING_REFERENCE.md)

Native Win32 GUI editor for Haegemonia SCP mission scripts (Tree and Blocks views). Built with
w64devkit (GCC), no external dependencies.

## Build

Build with `.\tools\script\build.bat` from the workspace root. Launch `tools\bin\scpeditor.exe`. [tests/](tests/) contains operation and UI checks.

With the game folder on the first line of `tools\script\deploy.local.txt`, each successful build also installs and verifies `scpeditor.exe` in that folder. Close the editor before rebuilding. Use `.\tools\script\build.bat local` to skip installation for one build, or remove the local configuration file to disable it.

## Blocks view

Choose **Blocks** on the toolbar or press **F6**. For a large mission, start with **Outline**, select a group or event and click **Focus**. This isolates that branch. **Show all** returns to the script; **Expand** opens the current scope. Search and timer results reveal their target even if its group is folded.

- Click an argument on a command to edit its value in the inspector. Short `Set` commands display both editable values on a single line. Click **+ more** to see the rest of a long argument list.
- Click a card to select the entire branch. Double-click a condition to edit its expression, or a linked script to open it. The colored cards and indentation show the original order and nesting, including IF, AND and OR.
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
2. Use **Ctrl+K** to filter the palette by name, description or parameter. Double-click a row or press Enter to insert it. **Insert** in the tree opens a searchable command picker. Templates provide editable starter parameters. Fill in IDs, paths and values and remove optional arguments you don't need. Functions marked `()` insert into a selected condition or parameter.
3. The inspector shows raw script expressions. For a string literal, type `"MainTimer"` including the quotes. For a variable or function, type `$SelectEntityID` or `GetActSolarSystem()` without quotes. Editing a comment does not rewrite the value, type or missing attributes.
4. Use **F7** to validate. Select a result to visit its node. Errors block saving; warnings cover unfamiliar names and types, unusual stock structures and unresolved links. **Changes** lists edits since opening or saving. Save also presents a review with the destination, warnings and changed fields.
5. **Ctrl+S** saves packed SCP. When starting from XML, choose a `.scp` destination. **Ctrl+Shift+S** saves to a new packed path. **File → Export XML copy** writes text without switching the current document or clearing its unsaved edits.

The tree uses blue for commands, orange for conditions, purple for events, green for script links and gray for Rem branches. Right-click a node for Insert, including sibling conditions (AND) and nested conditions (OR). Events go at the script root. Drop a branch near a row's edge to reorder it, or in the middle of a compatible group to move it inside. Escape cancels dragging.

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

Link navigation handles relative paths, `Game_Inf/Levels/...` paths and `.scp.xml` counterparts in a decoded levels tree. Validation follows inline includes to check for cycles. Templates and validation are editing aids; the game still determines runtime behavior.

## Format support

- Opens packed .scp (little-endian u32 size + zlib stream) and text .scp/.xml.
- **Save (Ctrl+S) writes PACKED .scp** - the game's mission loader is not
  reliable with text .scp files (a text file in the include chain breaks the
  whole mission script: timers/dialogues/tasks all stop working), so the
  packed format is the default. The game's own shipped scripts are all packed.
- The packer writes the full zlib stream INCLUDING the ADLER32 trailer -
  without it the game's zlib inflate rejects the file ("ZLib Error: ...")
  and the script fails to load. (Earlier builds omitted the trailer; that
  broke missions in BOTH text and packed form.)
- Attribute values are sanitized on save (NULs/control chars stripped) - an
  embedded NUL ("All\0") from the combo-box text read used to corrupt the
  XML and kill the game's script parser (the e5m5 mission bug).
- Checks the declared length, DEFLATE structure and Adler-32. XML requires one `Script` root and matching tags; comments, CDATA, type spellings and interleaved text are preserved. Limits: 32 MiB uncompressed, 128 levels, 200,000 nodes.
- Saves use a verified, same-directory temporary file and replace the destination only after a successful write. No `.bak` files are created. New, Open, linked navigation and Close offer Save / Discard / Cancel. A failed save leaves the current document open.

## Notes

- Undo keeps the last 100 snapshots. Browsing and expanding nodes does not modify the script.
- [Tests](tests/)
