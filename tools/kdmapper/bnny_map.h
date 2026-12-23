// bnny_map.h — C ABI around kdmapper for the Rust BnnyMenu.exe.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Maps a driver image from a file or memory. Returns the mapped base (0 on
// failure). *entry_status receives the driver's DriverEntry NTSTATUS.
// pool_tag is used for the pool-allocation fallback; 0 keeps the default.
__declspec(dllexport) uint64_t __stdcall bnny_map_driver_file(
    const wchar_t* path, uint32_t* entry_status, uint32_t pool_tag, int32_t* stage_out);

__declspec(dllexport) uint64_t __stdcall bnny_map_driver_memory(
    const uint8_t* data, uint32_t size, uint32_t* entry_status, uint32_t pool_tag,
    int32_t* stage_out);

// Unloads the vulnerable provider driver if it is still loaded.
__declspec(dllexport) void __stdcall bnny_unload_provider(void);

#ifdef __cplusplus
}
#endif
