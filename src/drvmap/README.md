# drvmap — BenchMem

Standalone WDM memory driver (`BenchMem.sys`) and a kdmapper-based loader
(`bench_mapper.exe`) with an on-target selftest. Windows 11 25H2 (build 26200),
x64.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

or `.\build.ps1`. Requires MSVC 2022 and a WDK content root containing
`Include/<ver>/km` and `Lib/<ver>/km/x64`. The script checks, in order:
`-DWDK_ROOT`, `WDKContentRoot`, `%TEMP%\opencode\wdk\pkg\c`, then the installed
Windows Kits tree.

Outputs:

```
build/BenchMem.sys
build/Release/bench_mapper.exe
```

## Run

Elevated shell:

```
build\Release\bench_mapper.exe build\BenchMem.sys
```

The mapper starts the kdmapper provider, maps the image, unloads the provider,
opens `\\.\BenchMem`, then exercises every verb against its own process. On a
clean run it prints `PING`, `BASE`, `READ`, `ALLOC`, `PROTECT`, `WRITE` and
`FREE` stages and exits 0.

Options:

- `--pool` — ExAllocatePool image allocation (default; the path already proven
  by this project's kdmapper binary).
- `--indpages` — MmAllocateIndependentPages allocation.
- `--no-test` — map any driver image and skip the BenchMem device selftest.

Exit codes: `0` ok, `2` not elevated, `3` image unreadable, `4` provider load
failed, `5` map/entry failed, `6` device open failed, `7` selftest failed.

## IOCTL surface

All requests use `METHOD_BUFFERED` and `FILE_ANY_ACCESS`; `MC_MEM` is the
40-byte header for the memory verbs.

| Code | Verb | Input | Output |
|---|---|---|---|
| 0x222000 | PING | — | `MC_PING` magic/version |
| 0x222004 | BASE | `MC_MODULE` pid + basename (empty = image) | filled base/size |
| 0x222008 | READ | `MC_MEM` pid/address/size | target bytes |
| 0x22200C | WRITE | `MC_MEM` + payload | bytes written |
| 0x222010 | PROTECT | `MC_MEM` + protection | old protection in `Result` |
| 0x222014 | ALLOC | `MC_MEM` pid/size/protection | address in `Result` |
| 0x222018 | FREE | `MC_MEM` pid/address | zeroed `Result` |

## Runtime shape

- Passive driver: device, dispatch table, symlink. No process, thread, image or
  registry callbacks; no worker threads; no timers.
- Target accessed by PID through `PsLookupProcessByProcessId`. Virtual-memory
  verbs open an `OBJ_KERNEL_HANDLE` on the process object, so user-mode handle
  callbacks never see the caller.
- Reads and writes go through `MmCopyVirtualMemory`; module base comes from the
  target PEB load-order list under `KeStackAttachProcess`.
- Mapped, not loaded: the image is absent from `PsLoadedModuleList`, and
  kdmapper removes its PiDDBCache/hash/unloaded-list traces.
- Device SDDL grants generic-all to built-in users so the menu process (game
  integrity, not SYSTEM) can open it.

## Boundaries

- Offsets pinned to build 26200: `EPROCESS->Peb` 0x2e0, `PEB->Ldr` 0x18,
  `LDR_DATA_TABLE_ENTRY` 0x30/0x40/0x58. A different build needs new constants
  in `drv/drv.h`.
- One mapped instance per boot: the named driver object and fixed device path
  survive a re-map.
- The kdmapper provider (`iqvw64e.sys`) is a BYOVD. Defender flags the loader;
  the machine's blocklist must permit the provider. This is the same provider
  path the project's existing shield already uses.
- Rename `MC_DEVICE_NAME`/`MC_SYMLINK_NAME`/the driver name together with the
  mapper's `MC_DEVICE_WIN32` for a per-deployment build.
- Selftest covers the driver ABI, not the game process. End-to-end verification
  against `GTA5_Enhanced.exe` is a separate run from the elevated shell.
