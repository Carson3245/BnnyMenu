// host.c — C11, Windows x64: loads payload.dll and keeps calling it.
#include <windows.h>
#include <stdio.h>

typedef LONG (WINAPI *MC_TICK)(void);
typedef ULONGLONG (WINAPI *MC_BASE)(void);

int wmain(int argc, wchar_t** argv)
{
    const wchar_t* path = argc > 1 ? argv[1] : L"payload.dll";
    HMODULE module = LoadLibraryW(path);
    if (!module)
    {
        wprintf(L"load failed: %lu\n", GetLastError());
        return 1;
    }

#pragma warning(suppress: 4055)
    MC_TICK tick = (MC_TICK)GetProcAddress(module, "McPayloadTick");
#pragma warning(suppress: 4055)
    MC_BASE base = (MC_BASE)GetProcAddress(module, "McPayloadBase");
    if (!tick || !base)
    {
        wprintf(L"exports missing\n");
        return 1;
    }

    wprintf(L"pid=%lu base=%016llx\n", GetCurrentProcessId(), (unsigned long long)base());
    fflush(stdout);

    for (;;)
    {
        Sleep(1000);
        wprintf(L"tick=%ld\n", tick());
        fflush(stdout);
    }
}
