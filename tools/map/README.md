# Map editor

[All tools](../README.md) · [Source](src/) · [Map format](../../MAP_SUBPROJECT.md)

Build with `.\tools\map\build.bat` from the workspace root. Launch `tools\bin\mapeditor.exe`. Build the [INF converter](../inf/README.md) too for binary levels. Accepting conversion decodes the selected file in place.

Open `level.inf` or use the new-map wizard. Edit entities on the canvas or in the inspector, check jump routes, then validate before deploying. Deploy also writes associated scripts, grids and GameText entries.

- [tests/](tests/) contains the map round-trip check. [extras/](extras/) contains the analyzer.
- [scripts/](scripts/) contains the Nova generator and validator. The generator defaults to the installed Steam game folder.
