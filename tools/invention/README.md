# Invention editor

[All tools](../README.md) · [Source](src/)

Build with `.\tools\invention\build.bat` from the workspace root. Launch `tools\bin\InventionEditor.exe`, choose **Scan Game** and select the game directory containing `Game_Inf`.

The editor works with invention tables, `techtree.inf` and GameText. [InvEditor.c](src/InvEditor.c) implements the UI, [invdata.c](src/invdata.c) handles invention tables and [ttcore.c](src/ttcore.c) handles the tech tree.
