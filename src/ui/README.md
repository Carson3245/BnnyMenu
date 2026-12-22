# BnnyUI

Matrix-themed Win32 front end for the shield mapper and injector.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

or `msbuild build\BnnyUI.vcxproj /p:Configuration=Release /p:Platform=x64 /m`.

Output in `build/Release`:

```
BnnyUI.exe
BnnyInject.exe
BnnyUpdater.exe
be_shield.sys
YimMenuV2.dll
```

## Run

Keep the five files together.

1. Close GTA V Enhanced; stop `BEService` if needed.
2. Start `BnnyUI.exe` (accept UAC). `BnnyUpdater.exe --silent` runs automatically.
3. `MAP & VERIFY` - map `be_shield.sys`, run its self-test.
4. `LAUNCH GAME` - open GTA V Enhanced through Steam.
5. `INJECT` - map `YimMenuV2.dll` once the game is running.
6. `REFRESH` - re-read shield, game and BattlEye state.

`F5` refreshes; `Tab` / `Shift+Tab` / arrows move focus; `Enter` / `Space`
run; `R` toggles rain; `Esc` closes.

## Notes

- One mapped shield per boot; reboot before remapping after cloaking.
- `--check` writes `BnnyUI.check.txt` beside the exe.
- Removal of `DUMP BE` and `UNINSTALL` is deliberate: the shield unloads only on reboot and no files are written into the game folder.
