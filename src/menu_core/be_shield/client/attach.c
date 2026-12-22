// attach.c — C11, Windows x64: process/module lookup and hiding the caller's own image.
#include "shield.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <wchar.h>

uint32_t ShieldFindProcess(const wchar_t* exe_name)
{
    if (!exe_name)
        return 0;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    uint32_t pid = 0;

    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            if (_wcsicmp(entry.szExeFile, exe_name) == 0)
            {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }

    CloseHandle(snapshot);
    return pid;
}

BOOL ShieldFindModule(SHIELD* shield, uint32_t pid, const wchar_t* module_name,
                      uint64_t* base, uint64_t* size)
{
    if (!module_name || !base || !size)
        return FALSE;

    MC_MODULE modules[512];
    uint32_t count = 0;
    if (!ShieldWalk(shield, pid, modules, 512, &count))
        return FALSE;

    for (uint32_t i = 0; i < count; i++)
    {
        const wchar_t* name = (const wchar_t*)modules[i].name;
        if (_wcsicmp(name, module_name) == 0)
        {
            *base = modules[i].base;
            *size = modules[i].size;
            return TRUE;
        }
    }

    return FALSE;
}

BOOL ShieldHideSelf(SHIELD* shield, HMODULE module)
{
    MODULEINFO info;
    if (!GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info)))
        return FALSE;

    return ShieldHideModule(shield, GetCurrentProcessId(),
                            (uint64_t)(uintptr_t)info.lpBaseOfDll, info.SizeOfImage);
}
