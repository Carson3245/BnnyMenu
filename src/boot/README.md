# BnnyBoot — GTA V Enhanced + BattlEye boot loader

Maps the shield driver with kdmapper, deploys the winmm preload flow into the
game folder, and starts GTA V Enhanced through Steam. The menu module is loaded
by the proxy at process start, before the BattlEye client arms and scans, and
the shield hides the proxy and menu from PEB/VAD module walks.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output:

```
build/Release/BnnyBoot.exe
build/Release/be_shield.sys
build/Release/winmm.dll
build/Release/YimMenuV2.dll
```

The post-build step copies the shield, proxy and menu next to the exe. Keep
those four files together when moving the loader.

## Run

1. Close GTA V Enhanced.
2. Stop the BE service if it is still running: `sc stop BEService`.
3. Run `BnnyBoot.exe`. Accept the UAC prompt.
4. The app maps `be_shield.sys`, waits for `\Device\BnnyShieldC5F2` to answer
   PING, copies `winmm_orig.dll`, the winmm proxy and `YimMenuV2.dll` into the
   game folder, then opens `steam://rungameid/3240220`.
5. Wait for the game to reach the main menu, then press INSERT.

Options: `--game <dir>`, `--driver`, `--proxy`, `--dll`, `--no-launch`,
`--no-elevate`, `--no-pause`, `--keep-driver`, `--no-shield`, `--doctor`,
`--uninstall`, `--help`.

## No-reboot path

The blocklist and HVCI are read at boot; there is no live toggle. A box with
both gates on cannot map the shield until it restarts. What it can do is skip the
map:

```
BnnyBoot.exe --no-shield
```

That writes `BnnyShieldless.flag` beside the proxy, deploys the same three files,
and starts the game. The proxy reads the marker before opening the device, skips
the ten-second wait, and loads `YimMenuV2.dll` without a hide. The menu is fully
functional; the module is visible to a PEB walk. Skipping the map also skips the
`BEService` stop check, because no BYOVD is involved.

Run `BnnyBoot.exe` once without the flag after a prepared reboot to get the
shield back; the same deploy deletes the stale marker.

## Machine prep

The map goes through `iqvw64e.sys`, a signed Intel driver on Microsoft's
vulnerable-driver blocklist. Windows 11 22H2 and later ship that list on, and
the Program Compatibility Assistant refuses the provider with a popup naming a
random ten-character service (kdmapper randomises the service name every run;
the popup never says `iqvw64e.sys`). Two values decide whether the map works:

```
HKLM\SYSTEM\CurrentControlSet\Control\CI\Config
    VulnerableDriverBlocklistEnable = 0   (DWORD)
HKLM\SYSTEM\CurrentControlSet\Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity
    Enabled = 0                           (DWORD)
```

`prepare.ps1` reads both, and writes them only with `-Apply`; `-Revert` restores
them. A reboot is required either way, because both are read at boot. `BnnyBoot
--doctor` prints the same state plus the shield's stage log
(`HKLM\SOFTWARE\BnnyShield`), so a box that fails names the gate.

The shield's hide path reads the PEB through `PsGetProcessPeb` rather than the
`EPROCESS` field, so a kernel outside the pinned 26100-26399 range still hides
modules; the offset selftest reports which of the three diagnostic fields miss.

## Sequence and why

The game imports `WINMM.dll`. A local `winmm.dll` in the game folder is loaded
by the Windows loader before the game entry point. Its `DllMain` opens the
shield device, hides the proxy, loads `YimMenuV2.dll`, and hides that too. The
system winmm is copied beside it as `winmm_orig.dll`; every proxy export is a
forwarder to that copy.

Runtime injection after the game is up is the path that failed before: the BE
kernel driver strips user handles and the APC stub never started. The preload
avoids both: the menu is inside the process before the BE client initializes,
and the shield removes the module ranges from the PEB and VAD.

The boot app deliberately **does not cloak the device**. `McHideDevice` deletes
the device name; the in-game proxy and the menu must still be able to open it.
The menu's own `Shield::Apply` hides the menu image, protects the process, and
then sends `MC_IOCTL_CLOAK` itself. The proxy's earlier handle stays valid, so
its final hide of `YimMenuV2.dll` still lands after the name is gone. Cloaking
from the loader before the game starts is what breaks this chain; BnnyBoot does
not do it.

## Boundaries

- The shield is pinned to Windows 11 25H2 build 26200. A different build needs
  new EPROCESS/PEB/LDR offsets in `be_shield`.
- `be_shield.sys` is unsigned; kdmapper's provider must be permitted by the
  vulnerable-driver blocklist. Defender flags the provider and the loader.
- A mapped shield cannot be unloaded. Reboot to clear it. Do not run two boot
  sessions in one boot; the named driver object and device remain.
- `--uninstall` removes the three deployed game files when their sizes match
  the payloads. It does not remove the mapped driver.
- BattlEye's kernel driver still loads with the game. The preload removes module
  names and ranges, not the image-load callback event; that timing is the part
  that needs a live test against the current BE build.
