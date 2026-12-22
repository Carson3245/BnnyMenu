# YimMenuV2

Experimental menu for GTA 5: Enhanced

## BattlEye mode (be_shield)

This tree is wired to the `be_shield` driver in `../menu_core/be_shield`.

```powershell
cmake -S YimMenuV2 -B build-yim -G "Visual Studio 17 2022" -A x64
cmake --build build-yim --config Release
```

Output: `build-yim\Release\YimMenuV2.dll` (a copy is in `bin\YimMenuV2.dll`).

1. Load `be_shield.sys` before the game. Test signing must be off for live BattlEye; use a mapper, or a properly signed image with `install.ps1`.
2. Launch GTA V Enhanced with BattlEye enabled.
3. Inject `YimMenuV2.dll` with a manual mapper at the main menu. A normal `LoadLibrary` injection is seen by BEDaisy's image-load callback before the menu can hide.
4. On startup the menu calls `Shield::Apply()`: it hides its own image, strips other processes' VM handle rights (BEService is exempt), and cloaks the driver.
5. Press `INSERT` or `Ctrl+\` to open the menu.

The shield is a hide layer, not a complete BattlEye bypass. BEDaisy's code-integrity and stack scans and the server heartbeat are not addressed here. A live session can still be dropped around five minutes.

## How to use

1. Download the latest version of FSL from [here](https://www.unknowncheats.me/forum/grand-theft-auto-v/616977-fsl-local-gtao-saves.html) and place WINMM.dll in your GTA V directory. Using FSL is now optional but highly recommended for account safety
2. Download YimMenuV2 from [GitHub Releases](https://github.com/YimMenu/YimMenuV2/releases/tag/nightly)
3. Download an injector, such as [Xenos](https://www.unknowncheats.me/forum/general-programming-and-reversing/124013-xenos-injector-v2-3-2-a.html)
4. Open Rockstar Launcher, select Grand Theft Auto V Enhanced, go to settings, and disable BattlEye. If you are using Steam or Epic Games, you may have to pass the -nobattleye command line parameter as well
5. Launch GTA V, then use your injector to inject YimMenuV2.dll at the main menu

## How to open the menu?

Press the `INSERT` key or `Ctrl+\` to open the menu
 
## Common issues

### I keep getting desynced from public sessions every five minutes

We currently do not have a BattlEye bypass, and legitimate hosts will eventually remove you due to a heartbeat failure. There is currently no way to stop this other than using an actual (private) bypass

### I removed FSL and all my progress disappeared!

FSL reroutes account save data to disk, so any progress made with FSL will only show up if you have FSL enabled. If you don't want this, you can also use YimMenuV2 without FSL, but this is not recommended

### I removed FSL and the game doesn't start up anymore

This is a known issue; delete "Documents/GTAV Enhanced/Profiles" to fix