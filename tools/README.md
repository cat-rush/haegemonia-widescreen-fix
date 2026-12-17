# Haegemonia tools

> The text in this README was written by AI.

Run `.\tools\build.bat` from the workspace root with w64devkit installed in `C:\w64devkit` or on `PATH`. Open the results in `tools/bin/`. Each project can also be built on its own:

| Project | Build from workspace root | Output in `tools/bin/` |
| --- | --- | --- |
| [Script editor](script/README.md) | `.\tools\script\build.bat` | `scpeditor.exe` |
| [Map editor](map/README.md) | `.\tools\map\build.bat` | `mapeditor.exe` |
| [Font editor](font/README.md) | `.\tools\font\build.bat` | `chrtool.exe` |
| [Invention editor](invention/README.md) | `.\tools\invention\build.bat` | `inventioneditor.exe` |
| [INF converter](inf/README.md) | `.\tools\inf\build.bat` | `inftool.exe` |

The map editor looks for `inftool.exe` beside itself when opening compiled levels. Keep them together when copying to another location. You can also drop a single `.inf` directly onto `inftool.exe` to inspect it and optionally convert it in place.

Each tool auto-installs when `deploy.local.txt` beside its build script specifies a game folder. This also applies to `tools\build.bat`. Pass `local` to an individual tool's build script to skip installation.

Each project owns its `src/`, `build.bat` and `README.md`. See `tests/` for checks. When compiling helpers, add `-Isrc` from the project directory for local headers.
