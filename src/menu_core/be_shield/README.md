# be_shield

WDM driver and CLI client that hide an injected module from the PEB and the process VAD tree on Windows 11 25H2 (build 26200).

## What it does

- `\Device\BnnyShieldB4E1`: buffered-IOCTL device open to `BUILTIN\Users`. Clients open it through `\\?\GLOBALROOT\Device\BnnyShieldB4E1`; the DOS symlink is not required. The loader and the in-game menu can both use it; per-client authorization was removed so the menu is not locked out while the loader runs.
- Read/write through `MmCopyVirtualMemory`.
- Kernel allocation, protection and free in the target (`ZwAllocateVirtualMemory`, `ZwProtectVirtualMemory`, `ZwFreeVirtualMemory`) through kernel handles, so BEDaisy's `ObRegisterCallbacks` never sees the caller.
- Kernel thread hijack (`PsSuspendThread`, `PsGetContextThread`, `PsSetContextThread`, `KeAlertThread`) with a user-supplied stub and completion flag; the original context is restored after each attempt.
- Bounded PEB `InLoadOrderLinks` walk returning base, size and base name.
- VAD AVL unlink/reinsert for a page-aligned range; the range is pinned with an MDL first.
- Module hide: remove the image VADs, then unlink the PEB entry and erase both loader names. A manual-mapped image has no PEB entry; the VAD removal still succeeds.
- Process hide: unlink `ActiveProcessLinks`; reinsert on request, drop the record on process exit.
- Handle protection: `ObRegisterCallbacks` strips `PROCESS_VM_*` and `PROCESS_DUP_HANDLE` from other processes' handles to the protected PID.
- Cloak: unlink the driver's KLDR entry, delete the symlink and the device object.
- Hide-driver: unlink the KLDR entry only and leave the device open, so the loader can unlink the driver before starting the game but still inject afterwards.

## What it does not do

- It is not a BattlEye heartbeat or session emulator. Public sessions can still drop after roughly five minutes when BE's heartbeat fails.
- It does not hide from a kernel-mode BE scanner or DMA. It hides from user-mode PEB, VAD and handle scans.
- The offsets are pinned to build 26200. Re-resolve `include/win_offsets.h` for any other build.

## Build

Requirements: MSVC 2022 x64, CMake 3.25+, and WDK 10.0.26100 kernel headers and libs.

If the system WDK has no `Include\*\km`, use the WDK NuGet package and point `WDKContentRoot` at its `c` folder:

```powershell
$wdk = "$env:TEMP\wdk"
New-Item -ItemType Directory -Force $wdk | Out-Null
Invoke-WebRequest "https://api.nuget.org/v3-flatcontainer/microsoft.windows.wdk.x64/10.0.26100.6584/microsoft.windows.wdk.x64.10.0.26100.6584.nupkg" -OutFile "$wdk\wdk.nupkg"
Copy-Item "$wdk\wdk.nupkg" "$wdk\wdk.zip" -Force
Expand-Archive "$wdk\wdk.zip" "$wdk\pkg" -Force
$env:WDKContentRoot = "$wdk\pkg\c"
```

Then, from the repository root:

```powershell
cmake -S src\menu_core\be_shield -B src\menu_core\be_shield\build -G "Visual Studio 17 2022" -A x64
cmake --build src\menu_core\be_shield\build --config Release
```

Outputs with the Visual Studio generator:

- `src\menu_core\be_shield\build\be_shield.sys`
- `src\menu_core\be_shield\build\Release\shield_client.exe`

The checked-in `bin` copies were built with Ninja and WDK 10.0.26100.6584.

## Load

The driver must be signed for normal `sc` loading. For local testing, either enable test signing and sign with a test certificate, or load the image with a manual mapper.

Test signing is offline-only. BattlEye refuses to run, or kicks, when test signing or kernel debugging is enabled, so a live session needs a properly signed image or a mapper that does not leave a service behind.

Manual mappers call `DriverEntry` with a NULL `DRIVER_OBJECT`. The entry point handles that by creating an anonymous driver object through `IoCreateDriver(NULL, ...)`; a named `\Driver\BnnyShield` object is only used if the anonymous creation fails.

If the host's vulnerable-driver blocklist rejects the mapper's provider with `0xC0000603`, set `HKLM\SYSTEM\CurrentControlSet\Control\CI\Config\VulnerableDriverBlocklistEnable` to `0` for the boot that performs the map. It can be set back to `1` immediately after the driver is mapped; the mapped image stays resident until the next reboot.

```powershell
# elevated PowerShell
.\src\menu_core\be_shield\install.ps1
```

`install.ps1` copies `bin\be_shield.sys` to `System32\drivers`, creates the `BnnyShield` kernel service, starts it, and pings the device. It does not enable test signing.

Manual service commands:

```powershell
sc.exe create BnnyShield type= kernel start= demand binPath= "C:\Windows\System32\drivers\be_shield.sys" DisplayName= "Bnny Shield"
sc.exe start BnnyShield
```

## Use

```powershell
shield_client ping
shield_client walk <pid>
shield_client read <pid> <address> <size> <file>
shield_client write <pid> <address> <file>
shield_client attach <pid> <module.dll>     # hide a loaded module
shield_client hide-range <pid> <base> <size>
shield_client unhide-range <pid> <base> <size>
shield_client protect <pid> [client_pid]    # strip other processes' VM handle rights
shield_client hide-process <pid>
shield_client show-process <pid>
shield_client cloak
```

Typical GTA V sequence:

```powershell
$gta = (Get-Process GTA5_Enhanced).Id
shield_client attach $gta menu.dll
shield_client protect $gta
shield_client cloak
```

`attach` only hides a module that is already loaded; it is not an injector. `protect` removes user-mode VM access to the game from every other process except `BEService` (blocking BE's own scanner is a kick). `cloak` deletes the device name; run it last, because it closes the path for new client processes.

`BnnyInject` opens the device through `\\?\GLOBALROOT\Device\BnnyShieldB4E1` for
kernel allocation and thread hijack; it pings and closes the device before
injection, so it does not hold a client slot. `BnnyUI` MAP & VERIFY maps
`be_shield.sys` with the kdmapper library linked into `BnnyUI.exe`.

## Test

Offline smoke test, no BattlEye. This validates load, copy, PEB walk, VAD unlink, and that the hidden DLL still executes.

```powershell
# elevated; test signing makes the driver loadable
.\src\menu_core\be_shield\sign-test.ps1 -EnableTestSigning
# reboot
.\src\menu_core\be_shield\install.ps1
.\src\menu_core\be_shield\test\offline.ps1
```

The harness starts `test\bin\host.exe`, loads `payload.dll`, reads its base/size from `walk`, checks the VAD with `VirtualQueryEx`, calls `hide-module`, and verifies the PEB entry, module list and VAD are gone while the host keeps executing the payload. It builds `host.exe` and `payload.dll` if they are missing.

`unhide-range` restores the VADs only; the PEB entry stays unlinked. The harness kills the host at the end rather than relying on unload.

Live test:

- Test signing must be off. BattlEye treats test signing and kernel debugging as flags; a test-signed driver is offline-only.
- Load with a mapper or a properly signed image. `install.ps1` only works with a signed image.
- `attach` is not an injector. A manual map plus an existing-thread hijack avoids the image-load and thread-create callbacks; `LoadLibrary` + `CreateRemoteThread` after BE starts is seen before the hide.
- Start `BEService`, launch the game, join a private session, then hide/protect/cloak. An immediate kick is load-time detection; a kick near five minutes is the heartbeat path; a full session is a pass for that session.

## Unload

```powershell
sc.exe stop BnnyShield
sc.exe delete BnnyShield
```

Close the client before stopping; an open device handle keeps the driver object alive.

## Limits

VAD surgery is inherently racy against a running process. Hide the module while the game is idle at the menu, not during a load or a session transition. Test in a VM first; a bad VAD edit is a bugcheck, not an error code.

BEDaisy registers image-load and thread-create callbacks. A DLL injected after BE starts is seen at load, and a remote thread whose start address is outside a known module is reported. `attach` cannot undo either event; the menu must be loaded before BE initializes, or mapped without an image load and started by hijacking an existing thread.
