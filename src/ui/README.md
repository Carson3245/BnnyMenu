# BnnyUI — shield map, preload install, game launch

Win32 front end over the same steps `BnnyBoot` runs from the console: map
`be_shield.sys` with kdmapper, install the winmm preload into the GTA V Enhanced
folder, start the game through Steam. Self-elevates on start; the status strip
refreshes every 1.5 s.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output in `build/Release`:

```
BnnyUI.exe
be_shield.sys
winmm.dll
YimMenuV2.dll
```

The post-build step stages the three payloads beside the exe. Keep the four files
together.

## Run

1. Close GTA V Enhanced.
2. `sc stop BEService` if it is still running — the BATTLEYE card must read
   STOPPED.
3. Start `BnnyUI.exe`, accept UAC.
4. `MAP & LAUNCH`: maps the shield, waits for PING, installs the preload, opens
   `steam://rungameid/3240220`.
5. At the main menu, press INSERT.

`DEPLOY ONLY` installs the three files without mapping or launching. `UNINSTALL`
removes them when their sizes match the payloads. `REFRESH` (F5) re-reads the
device, the game process and the service. Enter fires the primary button.

`BnnyUI.exe --check` writes `BnnyUI.check.txt` next to the exe with the preflight
state and exits — no window, no elevation, no IOCTL that changes anything.

## Cards

- **SHIELD** — device answers PING. Sub-line is the live kernel build and whether
  it matches the offset table the driver was pinned to.
- **GAME FOLDER** — `GTA5_Enhanced.exe` found in a standard Steam library.
- **BATTLEYE** — `BEService` state. RUNNING blocks the map button.
- **GAME PROCESS** — `GTA5_Enhanced.exe` / `GTA5.exe` presence.

## Sequences and why

The game imports `WINMM.dll`. The game-folder proxy loads before the entry point,
opens the shield device, hides itself, loads and hides `YimMenuV2.dll`. The menu's
`Shield::Apply` hides its own image, protects the process, then cloaks the
driver/device. BnnyUI never cloaks the device; the in-game proxy still has to
open it.

Mapping after the game is up is the path that failed before: the BE kernel driver
strips handles and the APC stub never started.

## Boundaries

- Offsets in `be_shield/include/win_offsets.h` are pinned to Windows 11 25H2
  build 26200. The SHIELD sub-line shows the live build; a mismatch is a real
  risk, not a cosmetic one.
- `be_shield.sys` is unsigned; kdmapper's provider must be allowed past the
  vulnerable-driver blocklist. Defender flags the provider and the loader.
- One mapped shield per boot. A cloaked device cannot be reopened; reboot.
- A mapped driver never unloads. `UNINSTALL` removes only the game-folder files.
