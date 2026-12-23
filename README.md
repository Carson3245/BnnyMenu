# BnnyMenu

Matrix-themed Win32 terminal for GTA V Enhanced (build 26300): in-game menu,
manual mapper and kernel shield in one kit. One executable, `BnnyMenu.exe`,
holds the terminal, the injector and the boot updater.

## Components

| Path | Output | Purpose |
|---|---|---|
| `rust/` + `Cargo.toml` | `BnnyMenu.exe` | Terminal UI, boot updater, subcommand host (Rust / eframe) |
| `src/inject` | static lib | PE mapper: map, imports, relocations, exceptions, entry (C++) |
| `tools/kdmapper` | static lib | kdmapper + provider, mapped into `BnnyMenu.exe` through a C ABI (C++) |
| `src/menu_core/be_shield` | `be_shield.sys` | Kernel hide layer and mapper device |
| `src/BnnyMenu` | `BnnyMenu.dll` | In-game BnnyMenu (ImGui, Phosphor theme, stock gifting bridge) |
| `docs/ui-theme.md` | - | Terminal theme and layout notes |

## Subcommands (same exe)

```
BnnyMenu.exe                       open the terminal
BnnyMenu.exe --check               preflight report -> BnnyMenu.check.txt
BnnyMenu.exe --selftest <dll>      mapper selftest, no target
BnnyMenu.exe --inject <args>       mapper worker (started by the terminal)
BnnyMenu.exe --no-update           skip the boot update check
BnnyMenu.exe --update              run only the update check (download/replace)
```

## Boot update

`BnnyMenu.exe` is built as a GUI-subsystem app, so no console window opens when
the kit is started; the update check runs silently before the terminal window
appears.

On every start the app asks GitHub for the latest release of
`Carson3245/BnnyMenu`. The tag is `v<version>`; a newer version means the
single release asset `BnnyMenu-<version>.zip` (the whole kit: `BnnyMenu.exe`,
`be_shield.sys`, `BnnyMenu.dll`, `version.txt`) is downloaded and extracted,
kit files beside the exe are replaced wholesale and the app restarts. Unchanged
bytes are left alone so a loaded driver is not disturbed. Offline, same or
older version, or any failure: the UI starts from disk as-is.

## Build

Toolchain: Rust 1.99 (MSVC x64), VS 2022 Build Tools, CMake 3.20+,
Windows SDK/WDK 10.0.26100, Node/LuaJIT/ImGui fetched by CMake.

```powershell
.\release.ps1 -Build     # driver, kdmapper lib, injector lib, BnnyMenu, cargo
.\release.ps1            # stage dist\BnnyMenu-<version>\ and .zip
.\release.ps1 -Publish -Clean   # one release, one zip asset, old ones removed
```

Direct build of the exe:

```powershell
cmake -S tools\kdmapper -B tools\kdmapper\build -G "Visual Studio 17 2022" -A x64
cmake --build tools\kdmapper\build --config Release
cmake -S src\inject -B src\inject\build -G "Visual Studio 17 2022" -A x64
cmake --build src\inject\build --config Release
cargo build --release
```

## Run

Keep `BnnyMenu.exe`, `be_shield.sys` and `BnnyMenu.dll` together.

1. Close GTA V Enhanced and stop `BEService`. Start `BnnyMenu.exe` (UAC).
2. `MAP & VERIFY` - map `be_shield.sys`, run its self-test, hold the handle.
3. `LAUNCH GAME` - publishes the device name and opens GTA V Enhanced.
4. `INJECT` at the main menu; Insert opens the in-game BnnyMenu terminal.

Keys: `F5` refresh, `R` toggle rain, `1` map, `2` launch, `3` inject,
`4` clear log.

## Boundaries

- `be_shield.sys` is unsigned; kdmapper's provider must be allowed past the driver blocklist.
- Kernel offsets are pinned to Windows 11 build 26300.
- One mapped shield per boot. A cloaked device cannot be reopened; reboot.
- Menu use is at your own risk.

## Credits

kdmapper (upstream MIT/GPL notices retained under `tools/kdmapper`); in-game
menu source under `src/BnnyMenu`.


