// main.c — C11, Windows x64: command surface for the be_shield driver.
#include "shield.h"
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static uint64_t McNumber(const wchar_t* text)
{
    return text ? _wcstoui64(text, NULL, 0) : 0;
}

static BOOL McReadFile(const wchar_t* path, void** data, DWORD* size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;

    LARGE_INTEGER length;
    if (!GetFileSizeEx(file, &length) || length.QuadPart <= 0 || length.QuadPart > MC_MAX_COPY)
    {
        CloseHandle(file);
        return FALSE;
    }

    void* buffer = malloc((size_t)length.QuadPart);
    if (!buffer)
    {
        CloseHandle(file);
        return FALSE;
    }

    DWORD read = 0;
    BOOL ok = ReadFile(file, buffer, (DWORD)length.QuadPart, &read, NULL) && read == (DWORD)length.QuadPart;
    CloseHandle(file);

    if (!ok)
    {
        free(buffer);
        return FALSE;
    }

    *data = buffer;
    *size = read;
    return TRUE;
}

static int McUsage(void)
{
    wprintf(L"usage: shield_client <verb> [args]\n"
            L"  ping\n"
            L"  read <pid> <addr> <size> <file>\n"
            L"  write <pid> <addr> <file>\n"
            L"  walk <pid>\n"
            L"  hide-range <pid> <base> <size> | unhide-range ...\n"
            L"  hide-module <pid> <base> [size]\n"
            L"  hide-process <pid> | show-process <pid>\n"
            L"  protect <pid> [client_pid]\n"
            L"  attach <pid> <module.dll> | self <module.dll>\n"
            L"  cloak\n");
    return 2;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2)
        return McUsage();

    SHIELD shield = { INVALID_HANDLE_VALUE };
    if (!ShieldOpen(&shield))
    {
        wprintf(L"open failed: %lu\n", GetLastError());
        return 1;
    }

    MC_PING ping;
    if (!ShieldPing(&shield, &ping))
    {
        wprintf(L"ping failed: %lu\n", GetLastError());
        ShieldClose(&shield);
        return 1;
    }

    int result = 0;
    const wchar_t* verb = argv[1];

    if (wcscmp(verb, L"ping") == 0)
    {
        wprintf(L"magic=%08x version=%u build=%u\n", ping.magic, ping.version, ping.build);
    }
    else if (wcscmp(verb, L"read") == 0 && argc >= 6)
    {
        uint32_t pid = (uint32_t)McNumber(argv[2]);
        uint64_t address = McNumber(argv[3]);
        uint32_t size = (uint32_t)McNumber(argv[4]);
        void* buffer = malloc(size ? size : 1);
        if (!buffer || !ShieldRead(&shield, pid, address, buffer, size))
        {
            wprintf(L"read failed: %lu\n", GetLastError());
            result = 1;
        }
        else
        {
            HANDLE file = CreateFileW(argv[5], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            DWORD written = 0;
            if (file == INVALID_HANDLE_VALUE || !WriteFile(file, buffer, size, &written, NULL))
                result = 1;
            if (file != INVALID_HANDLE_VALUE)
                CloseHandle(file);
        }
        free(buffer);
    }
    else if (wcscmp(verb, L"write") == 0 && argc >= 5)
    {
        uint32_t pid = (uint32_t)McNumber(argv[2]);
        uint64_t address = McNumber(argv[3]);
        void* data = NULL;
        DWORD size = 0;
        if (!McReadFile(argv[4], &data, &size) || !ShieldWrite(&shield, pid, address, data, size))
        {
            wprintf(L"write failed: %lu\n", GetLastError());
            result = 1;
        }
        free(data);
    }
    else if (wcscmp(verb, L"walk") == 0 && argc >= 3)
    {
        MC_MODULE modules[512];
        uint32_t count = 0;
        if (!ShieldWalk(&shield, (uint32_t)McNumber(argv[2]), modules, 512, &count))
        {
            wprintf(L"walk failed: %lu\n", GetLastError());
            result = 1;
        }
        for (uint32_t i = 0; i < count; i++)
            wprintf(L"%016llx %08llx %s\n", (unsigned long long)modules[i].base,
                    (unsigned long long)modules[i].size, (wchar_t*)modules[i].name);
    }
    else if (wcscmp(verb, L"hide-range") == 0 && argc >= 5)
    {
        if (!ShieldHideRange(&shield, (uint32_t)McNumber(argv[2]), McNumber(argv[3]), McNumber(argv[4])))
            result = 1;
    }
    else if (wcscmp(verb, L"unhide-range") == 0 && argc >= 5)
    {
        if (!ShieldUnhideRange(&shield, (uint32_t)McNumber(argv[2]), McNumber(argv[3]), McNumber(argv[4])))
            result = 1;
    }
    else if (wcscmp(verb, L"hide-module") == 0 && argc >= 4)
    {
        uint64_t size = argc >= 5 ? McNumber(argv[4]) : 0;
        if (!ShieldHideModule(&shield, (uint32_t)McNumber(argv[2]), McNumber(argv[3]), size))
            result = 1;
    }
    else if (wcscmp(verb, L"hide-process") == 0 && argc >= 3)
    {
        if (!ShieldHideProcess(&shield, (uint32_t)McNumber(argv[2])))
            result = 1;
    }
    else if (wcscmp(verb, L"show-process") == 0 && argc >= 3)
    {
        if (!ShieldShowProcess(&shield, (uint32_t)McNumber(argv[2])))
            result = 1;
    }
    else if (wcscmp(verb, L"protect") == 0 && argc >= 3)
    {
        uint32_t client = argc >= 4 ? (uint32_t)McNumber(argv[3]) : GetCurrentProcessId();
        if (!ShieldProtect(&shield, (uint32_t)McNumber(argv[2]), client))
            result = 1;
    }
    else if (wcscmp(verb, L"attach") == 0 && argc >= 4)
    {
        uint32_t pid = (uint32_t)McNumber(argv[2]);
        uint64_t base = 0, size = 0;
        if (!ShieldFindModule(&shield, pid, argv[3], &base, &size) ||
            !ShieldHideModule(&shield, pid, base, size))
        {
            wprintf(L"attach failed: %lu\n", GetLastError());
            result = 1;
        }
    }
    else if (wcscmp(verb, L"self") == 0 && argc >= 3)
    {
        HMODULE module = GetModuleHandleW(argv[2]);
        if (!module || !ShieldHideSelf(&shield, module))
        {
            wprintf(L"self failed: %lu\n", GetLastError());
            result = 1;
        }
    }
    else if (wcscmp(verb, L"cloak") == 0)
    {
        if (!ShieldCloak(&shield))
            result = 1;
    }
    else
    {
        result = McUsage();
    }

    ShieldClose(&shield);
    return result;
}
