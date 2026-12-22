// symoffsets.cpp - dump structure field offsets from a Windows PDB through DbgHelp.
// Usage: symoffsets <image-or-pdb> <type> [type...]
#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "dbghelp.lib")

namespace
{
    HANDLE g_process = nullptr;
    DWORD64 g_base = 0;

    void DumpType(const wchar_t* typeName)
    {
        char symbolBuffer[sizeof(SYMBOL_INFOW) + MAX_SYM_NAME * sizeof(wchar_t)] = {};
        auto* symbol = reinterpret_cast<SYMBOL_INFOW*>(symbolBuffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
        symbol->MaxNameLen = MAX_SYM_NAME;

        if (!SymGetTypeFromNameW(g_process, g_base, typeName, symbol))
        {
            wprintf(L"[!] %s: not found (error %lu)\n", typeName, GetLastError());
            return;
        }

        DWORD children = 0;
        if (!SymGetTypeInfo(g_process, g_base, symbol->TypeIndex, TI_GET_CHILDRENCOUNT, &children) ||
            children == 0)
        {
            wprintf(L"[!] %s: no children\n", typeName);
            return;
        }

        const DWORD bytes = sizeof(TI_FINDCHILDREN_PARAMS) + children * sizeof(ULONG);
        std::vector<unsigned char> storage(bytes);
        auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(storage.data());
        params->Count = children;
        params->Start = 0;

        if (!SymGetTypeInfo(g_process, g_base, symbol->TypeIndex, TI_FINDCHILDREN, params))
        {
            wprintf(L"[!] %s: children failed\n", typeName);
            return;
        }

        wprintf(L"# %s size=0x%lx\n", typeName, static_cast<unsigned long>(symbol->Size));

        for (DWORD i = 0; i < children; i++)
        {
            const DWORD id = params->ChildId[i];
            PWSTR name = nullptr;
            ULONG offsetBits = 0;
            ULONG64 length = 0;

            if (!SymGetTypeInfo(g_process, g_base, id, TI_GET_SYMNAME, &name))
                continue;
            SymGetTypeInfo(g_process, g_base, id, TI_GET_OFFSET, &offsetBits);
            SymGetTypeInfo(g_process, g_base, id, TI_GET_LENGTH, &length);

            wprintf(L"%s.%s=0x%lx len=0x%llx\n", typeName, name,
                    static_cast<unsigned long>(offsetBits / 8),
                    static_cast<unsigned long long>(length));
            LocalFree(name);
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 3)
    {
        wprintf(L"usage: symoffsets <image> <type> [type...]\n");
        return 1;
    }

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_ANYTHING |
                  SYMOPT_IGNORE_NT_SYMPATH);

    g_process = GetCurrentProcess();

    // The PDB sits beside the image or in the same directory; DbgHelp resolves it
    // from the image's CodeView record when the symbol path points there.
    wchar_t directory[MAX_PATH] = {};
    wcsncpy_s(directory, argv[1], _TRUNCATE);
    wchar_t* slash = wcsrchr(directory, L'\\');
    if (slash != nullptr)
        *slash = 0;

    if (!SymInitializeW(g_process, directory, FALSE))
    {
        wprintf(L"[-] SymInitialize failed: %lu\n", GetLastError());
        return 2;
    }

    g_base = SymLoadModuleExW(g_process, nullptr, argv[1], nullptr, 0, 0, nullptr, 0);
    if (g_base == 0)
    {
        wprintf(L"[-] SymLoadModuleEx failed: %lu\n", GetLastError());
        SymCleanup(g_process);
        return 3;
    }

    wprintf(L"# module base 0x%llx symbols=%s\n", static_cast<unsigned long long>(g_base),
            g_base != 0 ? L"loaded" : L"missing");

    for (int i = 2; i < argc; i++)
        DumpType(argv[i]);

    SymCleanup(g_process);
    return 0;
}
