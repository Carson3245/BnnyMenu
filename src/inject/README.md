# BnnyInject

Manual mapper over the `be_shield` device. Opens neither `CreateRemoteThread` nor
`LoadLibrary` in the target: dependencies are loaded through the existing loader
path only when missing, and the entry stub runs from the device's APC route.

## Commands

```
BnnyMenu.exe --name GTA5_Enhanced.exe --handle <h> --dll YimMenuV2.dll
BnnyMenu.exe --name GTA5_Enhanced.exe --handle <h> --probe
BnnyMenu.exe --handle <h> --resolve
BnnyMenu.exe --selftest YimMenuV2.dll
```

The terminal starts the mapper as `BnnyMenu.exe --inject <args>`; the mapper is
a C++ static library (`bnny_inject_lib`) linked into the one Rust exe. The UI
obtains the inheritable handle after MAP & VERIFY and passes it as `--handle`;
the device name is cloaked by then.

## What was removed

The dump-only surface (`--dump`, `--dumpmod`, `--module`, `--listmods`,
`--offsets`, `--out`, `--build`, `DumpKernelModule`, `DumpGameOffsets`,
`DumpProcessImage`, `PrintModuleList`, the kernel-read helpers and the
`offsets.hpp` include) is gone. The mapper no longer pulls the offset table
into its process.

## Crash fixes

1. **TLS removed from the menu image; TLS-declaring images refused.**
   `ExceptionHandler.cpp` held the only `thread_local` in YimMenuV2. A manually
   mapped image has no loader-created TLS index or per-thread TLS block, so any
   access resolves through a TEB slot the loader never initialised. The variable
   is now a plain `static int`, and `YimMenuV2.dll` exports no Thread Storage
   Directory (verified with `dumpbin /headers`). The mapper also refuses any
   image that declares a static TLS directory up front (`image requires loader
   TLS`), and the selftest checks the same.
2. **Stub pages tracked; freed only when no thread can still be in them.** The
   0x6000 RX stub page used to be reused across stages and freed after a fixed
   50 ms window on success. The driver reports threads left in flight
   (`MC_STEP_INFLIGHT`, inside a call the stub made) or unrestored
   (`MC_STEP_UNRESTORED`); a created thread or a stub that entered without its
   flag also leaves a thread that may still reach the page. Every allocated
   stub page is tracked: a touched page is never rewritten, and the next stage
   gets a fresh 0x6000 page. A page with such a thread stays mapped for the
   session; pages with no remaining thread are freed after one 50 ms grace
   window for the ret epilogue.
3. **Hide-module 1168 logged, not failed.** A manual map has no PEB entry, and
   VAD surgery is off in this driver build, so the second
   `MC_IOCTL_HIDE_MODULE` returns 1168 (`STATUS_NOT_FOUND`). That state now
   prints an informational line (no PEB entry, VAD surgery off; no loader list
   names it) instead of `hide-module failed`.
4. **Selftest alignment updates.** Import/relocation counts track the rebuilt
   menu; 13/13 checks pass.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```
