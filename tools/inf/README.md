# INF converter

[All tools](../README.md) · [Source](src/inftool.c) · [INF grammar](../../MAP_SUBPROJECT.md#L29-L41)

Build with `.\tools\inf\build.bat` from the workspace root. Launch `tools\bin\inftool.exe` without arguments for interactive mode, or use the command line:

```powershell
.\tools\bin\inftool.exe help
.\tools\bin\inftool.exe check ".\decoded_gameinf\Levels\Level Multiplayer Friends\level.inf"
.\tools\bin\inftool.exe decode packed.inf text.inf
.\tools\bin\inftool.exe encode text.inf repacked.inf
.\tools\bin\inftool.exe roundtrip packed.inf
```

`decode` and `encode` replace the input when no output path is supplied. The [map editor](../map/README.md) uses `decode` for compiled levels.

Known limitation: `check` reports `expected '['` on the workspace's `Start.inf.mod`. Use the Friends level above for a smoke test.
