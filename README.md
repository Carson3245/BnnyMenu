# BnnyMenu

Matrix-themed Win32 launcher and manual mapper for GTA V Enhanced (build 26300, PC Enhanced 1.73 stock client gifting).

## Components

| Path | Output | Purpose |
|---|---|---|
| `src/ui` | `BnnyUI.exe` | Matrix launcher: MAP & VERIFY, LAUNCH GAME, INJECT, REFRESH; 2x2 status cards; log |
| `src/inject` | `BnnyInject.exe` | Manual mapper over the `be_shield` device: PE map, imports, relocations, exceptions, entry call |
| `src/updater` | `BnnyUpdater.exe` | Silent auto-updater from GitHub Releases (`latest.ini`, SHA-256 verified swaps) |
| `src/menu_core/be_shield` | `be_shield.sys` | Kernel hide layer and mapper device |
| `tools/kdmapper` | `kdmapper` libs | Driver mapping used by `BnnyUI` MAP & VERIFY |
| `src/YimMenuV2` | `YimMenuV2.dll` | Modified YimMenuV2 with gifting bridge and stock-client gifting |
| `lua/stock_gift.lua` | `stock_gift.lua` | Lua gift panel copied to `%APPDATA%\YimMenuV2\scripts` |

## Build

Toolchain: Visual Studio 2022 Build Tools (MSVC x64), CMake 3.20+, Windows SDK 10.0.26100.

```powershell
# Launcher (MSBuild; stages be_shield.sys, YimMenuV2.dll, BnnyInject.exe)
msbuild src\ui\build\BnnyUI.vcxproj /p:Configuration=Release /p:Platform=x64 /m /v:m /nologo

# Injector
cmake -S src\inject -B src\inject\build -G "Visual Studio 17 2022" -A x64
cmake --build src\inject\build --config Release

# Updater
cmake -S src\updater -B src\updater\build -G "Visual Studio 17 2022" -A x64
cmake --build src\updater\build --config Release

# Optional full rebuild through the release script
.\release.ps1 -Build
```

## Run

Keep these files together in one folder:

```
BnnyUI.exe
BnnyInject.exe
BnnyUpdater.exe
be_shield.sys
YimMenuV2.dll
```

1. Close GTA V Enhanced and stop `BEService`.
2. Start `BnnyUI.exe` and accept UAC.
3. `MAP & VERIFY`, then `LAUNCH GAME`, wait for the main menu, then `INJECT`.
4. Insert opens the menu.

`BnnyUI.exe --check` runs the non-elevated preflight and writes `BnnyUI.check.txt`.
`BnnyInject.exe --selftest YimMenuV2.dll` checks PE parse, imports, relocations, exceptions and stubs without a target.

## Auto-update

`BnnyUI.exe` starts `BnnyUpdater.exe --silent` beside itself. The updater reads:

```
https://github.com/Carson3245/BnnyMenu/releases/latest/download/latest.ini
```

`latest.ini` is ASCII:

```
version=<numeric dotted version>
file=<name> sha256=<64 hex>
```

When the manifest version is newer than `version.txt`, each listed file is downloaded, SHA-256 verified, and swapped into the app folder. Running executables are renamed to `.old` before their replacement is placed. If offline or already current, the updater exits silently with code 0.

Manual update check:

```powershell
BnnyUpdater.exe --check
```

## Release

```powershell
# bump VERSION, build, stage dist\BnnyMenu-<version>, write latest.ini, zip
.\release.ps1 -Build

# publish to GitHub Releases (requires gh auth)
.\release.ps1 -Publish
```

The release uploads `BnnyUI.exe`, `BnnyInject.exe`, `BnnyUpdater.exe`, `be_shield.sys`, `YimMenuV2.dll`, `version.txt`, `latest.ini` and `BnnyMenu-<version>.zip`.

## Boundaries

- `be_shield.sys` is unsigned; kdmapper's provider must be allowed past the driver blocklist.
- Kernel offsets are pinned to Windows 11 build 26300.
- One mapped shield per boot. A cloaked device cannot be reopened; reboot.
- Menu use is at your own risk.

## Credits

YimMenuV2 and kdmapper (upstream MIT/GPL notices retained in their folders).
