# BnnyMenu

In-game menu for GTA V Enhanced (build 26300), built by the BnnyMenu authors.

It is the image `BnnyMenu.exe` maps at the main menu. The kernel hide layer is
`../menu_core/be_shield`; `BnnyMenu.exe` holds the entry, escapes the menu from
the PEB/VAD and passes the shield device through to this DLL.

## Build

```powershell
cmake -S src\BnnyMenu -B src\BnnyMenu\build -G "Visual Studio 17 2022" -A x64
cmake --build src\BnnyMenu\build --config Release
```

Output: `src\BnnyMenu\build\Release\BnnyMenu.dll` (staged by `release.ps1`).

## Use

1. Start `BnnyMenu.exe`, run `MAP & VERIFY`, then `LAUNCH GAME`.
2. At the main menu press `INJECT`.
3. `INSERT` or `Ctrl+\` opens the menu.

## Design

- Phosphor terminal theme: near-black panels, one green accent, Consolas faces,
  sharp corners (`src/core/frontend/manager/styles/Themes.cpp`).
- `BNNYMENU` terminal layout as the default style: brand band, left submenu
  rail, category selectors, options column (`.../styles/Classic/Classic.cpp`).
- Settings live under `%APPDATA%\BnnyMenu` (`imgui.ini`, `themes.json`);
  scripts remain under `%APPDATA%\BnnyMenu\scripts`.

## Menu contents

- Self, Vehicle, Teleport, Network, Players, World, Recovery, Settings and the
  Debug submenu (Misc, Globals, Locals, Scripts).
- Stock-client gifting bridge and the BnnyMenu theme.

The shield is a hide layer, not a complete BattlEye bypass. BEDaisy's
code-integrity and stack scans and the server heartbeat are not addressed here.

## Notes

- FSL is optional but recommended for account safety.
- The game runs with BattlEye off for this route; the shield covers the mapped
  image, not a battlEye-enabled session.
- Menu use is at your own risk.
