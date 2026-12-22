// shield.h — C11/C++20, Windows x64: the usermode face of the be_shield device.
#pragma once
#include <windows.h>
#include <stdint.h>
#include "shared.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SHIELD
{
    HANDLE device;
} SHIELD;

BOOL ShieldOpen(SHIELD* shield);
VOID ShieldClose(SHIELD* shield);
BOOL ShieldPing(SHIELD* shield, MC_PING* ping);

BOOL ShieldRead(SHIELD* shield, uint32_t pid, uint64_t address, void* buffer, uint32_t size);
BOOL ShieldWrite(SHIELD* shield, uint32_t pid, uint64_t address, const void* buffer, uint32_t size);
BOOL ShieldWalk(SHIELD* shield, uint32_t pid, MC_MODULE* modules, uint32_t capacity, uint32_t* count);

BOOL ShieldHideRange(SHIELD* shield, uint32_t pid, uint64_t base, uint64_t size);
BOOL ShieldUnhideRange(SHIELD* shield, uint32_t pid, uint64_t base, uint64_t size);
BOOL ShieldHideModule(SHIELD* shield, uint32_t pid, uint64_t base, uint64_t size);
BOOL ShieldHideProcess(SHIELD* shield, uint32_t pid);
BOOL ShieldShowProcess(SHIELD* shield, uint32_t pid);
BOOL ShieldProtect(SHIELD* shield, uint32_t pid, uint32_t client_pid);
BOOL ShieldCloak(SHIELD* shield);
BOOL ShieldHideDriver(SHIELD* shield);

uint32_t ShieldFindProcess(const wchar_t* exe_name);
BOOL ShieldFindModule(SHIELD* shield, uint32_t pid, const wchar_t* module_name,
                      uint64_t* base, uint64_t* size);
BOOL ShieldHideSelf(SHIELD* shield, HMODULE module);

#ifdef __cplusplus
}
#endif
