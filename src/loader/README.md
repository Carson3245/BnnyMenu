# BnnyLoader

Win32 launcher and manual-map injector for `YimMenuV2.dll`. The kernel path uses
`be_shield` for allocation and thread hijack; the user-mode path is the fallback.

## Build

```powershell
cmake -S loader -B loader/build -G "Visual Studio 17 2022" -A x64
cmake --build loader/build --config Release
```

Output: `loader/build/Release/BnnyLoader.exe` (copied to `loader/bin/`).

## Use

1. Map or load `menu_core/be_shield/bin/be_shield.sys`. The device must answer
   the launcher's ping; the sidebar shows `SHIELD DRIVER / Active`. The loader
   immediately unlinks the driver from `PsLoadedModuleList` but keeps the device.
2. Start `GTA5_Enhanced.exe` and wait for the main menu.
3. Run `BnnyLoader.exe`. The target card auto-detects the game and its PID.
4. Confirm the module path points at `YimMenuV2/bin/YimMenuV2.dll`.
5. Press `INJECT`. The log reports the path used and any stage failure.
6. Press `INSERT` in game to open the menu.

The loader never disables BattlEye. The menu hides its own image and cloaks the
device during `Shield::Apply()`.

## Injection order

- Kernel first: `MC_IOCTL_ALLOC` / `MC_IOCTL_COPY` / `MC_IOCTL_MEMPROTECT` map
  the image through kernel handles, then `MC_IOCTL_EXEC` suspends a candidate
  thread, points it at a stub, alerts it and waits for the stub's flag.
- User fallback: `OpenProcess` + manual map + `NtAlertResumeThread`, used when
  the device is absent or the kernel path fails before the entry point runs.
- Imports are resolved from the target's own export tables; missing modules are
  loaded with a stubbed `LoadLibraryW` call on a hijacked thread.
- If the entry point has started (`stage >= 2`) the loader never retries or
  frees the image: a second `DllMain` would corrupt the menu.

## Test harness

```powershell
# builds bin/probe.dll, bin/probe_raw.dll and bin/inject_test.exe
cmd /c "%TEMP%\opencode\build_loader_test.bat"

# inject into a disposable console
$p = Start-Process cmd.exe -ArgumentList '/k' -PassThru
loader\bin\inject_test.exe $p.Id loader\bin\probe.dll
Stop-Process -Id $p.Id
```

A successful run prints `OK` and writes `%TEMP%\bnny_probe.txt`. The raw payload
(`probe_raw.dll`) has no CRT and checks the relocation/stub path in isolation.

## Failure modes

- `shield device unavailable`: driver not loaded, or already cloaked by the menu.
- `kernel exec stopped at stage 0/1`: no candidate thread accepted the stub;
  usually every early thread is in a non-alertable wait.
- `entry point was called but did not signal`: `DllMain` crashed or deadlocked;
  the image is intentionally leaked.
- `StartService failed: 577`: unsigned driver with test signing off. Map the
  driver or enable test signing; do not disable BattlEye.
- `OpenProcess failed`: BEDaisy stripped the handle. The kernel path is the one
  that bypasses this; if both fail, nothing was injected.
