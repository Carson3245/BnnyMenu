# BnnyInject

Manual mapper over the `be_shield` device. Opens neither `CreateRemoteThread` nor
`LoadLibrary` in the target: dependencies are loaded through the existing loader
path only when missing, and the entry stub runs from the device's APC route.

## Commands

```
BnnyInject --name GTA5_Enhanced.exe --handle <h> --dll YimMenuV2.dll
BnnyInject --name GTA5_Enhanced.exe --handle <h> --probe
BnnyInject --handle <h> --resolve
BnnyInject --selftest YimMenuV2.dll
```

The UI obtains the inheritable handle and passes it as `--handle`; the device
name is cloaked by then.

## What was removed

The dump-only surface (`--dump`, `--dumpmod`, `--module`, `--listmods`,
`--offsets`, `--out`, `--build`, `DumpKernelModule`, `DumpGameOffsets`,
`DumpProcessImage`, `PrintModuleList`, the kernel-read helpers and the
`offsets.hpp` include) is gone. The mapper no longer pulls the offset table
into its process.

## Crash fixes

1. **TLS removed from the menu image.** `ExceptionHandler.cpp` held the only
   `thread_local` in YimMenuV2. A manually mapped image has no loader-created
   TLS index or per-thread TLS block, so any access resolves through a TEB slot
   the loader never initialised. The variable is now a plain `static int`, and
   `YimMenuV2.dll` exports no Thread Storage Directory (verified with
   `dumpbin /headers`). This was the trigger for the `script callback faulted`
   cascade after the first script tick.
2. **Stub page released after entry.** The 0x6000 RX page used by the entry
   shim was leaked in the target on success. It is now freed after a short
   preemption window once the completion flag is set.
3. **Hide result accepts STATUS_NOT_FOUND.** A manual map has no PEB entry, so
   the second `MC_IOCTL_HIDE_MODULE` can return 1168 after the VAD is already
   hidden. That state now reports success instead of `hide-module failed`.
4. **Selftest alignment updates.** Import/relocation counts track the rebuilt
   menu; 12/12 checks pass.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```
