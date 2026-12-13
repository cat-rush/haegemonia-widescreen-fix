# Font editor

[All tools](../README.md) · [Source](src/) · [Font format](../../DECOMPILE.md#text-and-fonts)

Build with `.\tools\font\build.bat` from the workspace root. Launch `tools\bin\chrtool.exe` to open a `.chr`, edit glyph rectangles or generate an atlas from a system font. Keep the `.chr` and its referenced images together.

[tests/](tests/) contains round-trip and generation checks. [chr_scale.ps1](scripts/chr_scale.ps1) is a separate scaling utility.
