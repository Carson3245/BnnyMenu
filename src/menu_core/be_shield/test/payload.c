// payload.c — C11, Windows x64: benign DLL used to validate PEB/VAD hiding.
#include <windows.h>

static volatile LONG g_ticks;

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    UNREFERENCED_PARAMETER(module);
    UNREFERENCED_PARAMETER(reserved);

    if (reason == DLL_PROCESS_ATTACH)
        InterlockedExchange(&g_ticks, 0);

    return TRUE;
}

__declspec(dllexport) LONG McPayloadTick(void)
{
    return InterlockedIncrement(&g_ticks);
}

__declspec(dllexport) ULONGLONG McPayloadBase(void)
{
    return (ULONGLONG)(ULONG_PTR)GetModuleHandleW(L"payload.dll");
}
