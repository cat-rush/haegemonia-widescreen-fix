# Haegemonia tools

Run `.\tools\build.bat` from the workspace root with w64devkit installed in `C:\w64devkit` or on `PATH`. Open the results in `tools/bin/`. Each project can also be built on its own:

| Project | Build from workspace root | Output in `tools/bin/` |
| --- | --- | --- |
| [Script editor](script/README.md) | `.\tools\script\build.bat` | `scpeditor.exe` |
| [Map editor](map/README.md) | `.\tools\map\build.bat` | `mapeditor.exe` |
| [Invention editor](invention/README.md) | `.\tools\invention\build.bat` | `InventionEditor.exe` |
| [Font editor](font/README.md) | `.\tools\font\build.bat` | `chrtool.exe` |
| [INF converter](inf/README.md) | `.\tools\inf\build.bat` | `inftool.exe` |

The map editor looks for `inftool.exe` beside itself when opening compiled levels. Keep them together when copying to another location. Builds only write local outputs; deployment is manual.

Each project owns its `src/`, `build.bat` and `README.md`. Optional `tests/`, `scripts/` and `extras/` hold separate utilities. When compiling helpers, add `-Isrc` from the project directory for local headers. The [DXT converter](extras/texture/) is a standalone texture utility.
