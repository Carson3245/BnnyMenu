# BnnyMenu

Matrix-themed Win32 launcher and manual mapper for GTA V Enhanced (build 26300).

## Components

| Path | Output | Purpose |
|---|---|---|
| `src/ui` | `BnnyUI.exe` | Matrix launcher: MAP & VERIFY, LAUNCH GAME, INJECT, REFRESH; 2x2 status cards; log |
| `src/inject` | `BnnyInject.exe` | Manual mapper over the `be_shield` device: PE map, imports, relocations, exceptions, entry call |
| `src/menu_core/be_shield` | `be_shield.sys` | Kernel hide layer and mapper device |
| `tools/kdmapper` | `kdmapper` libs | Driver mapping used by `BnnyUI` MAP & VERIFY |

`INJECT` maps an image supplied beside `BnnyUI.exe` (default `YimMenuV2.dll`); the
mapped image is not built from this tree.

## Build

Toolchain: Visual Studio 2022 Build Tools (MSVC x64), CMake 3.20+, Windows SDK
10.0.26100; the driver needs WDK 10.0.26100 kernel headers and libs.

```powershell
# Driver (WDK; produces src\menu_core\be_shield\build\be_shield.sys)
cmake -S src\menu_core\be_shield -B src\menu_core\be_shield\build -G "Visual Studio 17 2022" -A x64
cmake --build src\menu_core\be_shield\build --config Release

# Injector
cmake -S src\inject -B src\inject\build -G "Visual Studio 17 2022" -A x64
cmake --build src\inject\build --config Release

# Launcher (stages be_shield.sys and BnnyInject.exe beside BnnyUI.exe)
cmake -S src\ui -B src\ui\build -G "Visual Studio 17 2022" -A x64
cmake --build src\ui\build --config Release
```

## Run

Keep these files together in one folder:

```
BnnyUI.exe
BnnyInject.exe
be_shield.sys
```

Copy the image to map (for example `YimMenuV2.dll`) beside them.

1. Close GTA V Enhanced and stop `BEService`.
2. Start `BnnyUI.exe` and accept UAC.
3. `MAP & VERIFY`, then `LAUNCH GAME`, wait for the main menu, then `INJECT`.
4. Insert opens the menu.

`BnnyUI.exe --check` runs the non-elevated preflight and writes `BnnyUI.check.txt`.
`BnnyInject.exe --selftest YimMenuV2.dll` checks PE parse, imports, relocations,
exceptions and stubs without a target.

If `BnnyUpdater.exe` is present beside `BnnyUI.exe`, the launcher starts it
silently; it reads `latest.ini` from GitHub Releases and verifies SHA-256.

## Release

```powershell
# bump VERSION, build driver/injector/launcher, stage dist\BnnyMenu-<version>, zip
.\release.ps1 -Build

# publish to GitHub Releases (requires gh auth)
.\release.ps1 -Publish
```

The staged release contains `BnnyUI.exe`, `BnnyInject.exe`, `be_shield.sys`,
`version.txt`, `latest.ini` and `BnnyMenu-<version>.zip`.

## Boundaries

- `be_shield.sys` is unsigned; kdmapper's provider must be allowed past the driver blocklist.
- Kernel offsets are pinned to Windows 11 build 26300.
- One mapped shield per boot. A cloaked device cannot be reopened; reboot.
- Menu use is at your own risk.

## Credits

kdmapper (upstream MIT/GPL notices retained under `tools/kdmapper`).
