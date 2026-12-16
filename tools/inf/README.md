# INF converter

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/inftool.c) · [INF grammar](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/tools-1.2/MAP_SUBPROJECT.md#L29-L41)

**Drag and drop:** Drop one `.inf` file onto `inftool.exe`, or drag it into the `inf>` prompt and press Enter. InfTool shows the detected format and counts. Type `y` to convert the file **in place** (binary to text, text to binary); press Enter to leave it unchanged. Encoding discards comments and text formatting. To inspect only, type `check` followed by a space, drag the file into the prompt and press Enter.

Build with `.\tools\inf\build.bat` from the workspace root. If `tools/inf/deploy.local.txt` specifies a game folder, the build installs and verifies `inftool.exe` there. Add `local` to skip installation. Launch `tools\bin\inftool.exe` without arguments for interactive mode, or use the command line:

```powershell
.\tools\bin\inftool.exe help
.\tools\bin\inftool.exe check "level.inf"
.\tools\bin\inftool.exe decode packed.inf text.inf
.\tools\bin\inftool.exe encode text.inf repacked.inf
.\tools\bin\inftool.exe roundtrip packed.inf
```

`decode` and `encode` replace the input when no output path is supplied. The [map editor](../map/README.md) uses `decode` for compiled levels.

`roundtrip` converts a binary INF through text in memory and compares the re-encoded bytes with the source. `DIFF` returns a nonzero exit status. `decodeall` requires separate input and output directories; it skips text and links, continues past failed files and returns a nonzero status if any failed.

Limits: 255 values per key, 128 section levels and 64 MiB per file. Preprocessor directives are unsupported. Keep `#` references quoted. Run `python tools/inf/tests/check.py tools/bin/inftool.exe` for scratch-file tests, optionally adding the installed `Game_Inf` path for a read-only comparison against the binary files.
