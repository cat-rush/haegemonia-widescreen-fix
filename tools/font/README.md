# Font editor

> The text in this README was written by AI.

[All tools](../README.md) · [Source](src/) · [Font format](https://github.com/cat-rush/haegemonia-widescreen-fix/blob/tools-1.2/DECOMPILE.md#text-and-fonts)

Build with `.\tools\font\build.bat` from the workspace root. Launch `tools\bin\chrtool.exe` to open a `.chr`, edit glyph rectangles or generate an atlas from a system font. Keep the `.chr` and its referenced images together.

The editor uses the Windows message font and opens at 1440 × 900, capped to the available desktop. Choose an atlas page and zoom on the top bar. Select a glyph in the atlas to inspect its character, pixel dimensions and rectangle. The right panel scrolls on shorter screens. Type below the atlas to update the preview; its scale is independent of the atlas zoom and font generation settings.

With a game directory in `tools/font/deploy.local.txt`, the build also installs and verifies `chrtool.exe` in that directory. Use `.\tools\font\build.bat local` for a local-only build.

[tests/](tests/) contains round-trip and generation checks.
