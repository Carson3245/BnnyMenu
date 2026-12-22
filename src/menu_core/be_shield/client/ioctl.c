// ioctl.c — C11, Windows x64: CreateFile and DeviceIoControl wrappers for the shield device.
#include "shield.h"
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

static BOOL McCall(SHIELD* shield, DWORD code, const void* in, DWORD in_size,
                   void* out, DWORD out_size, DWORD* bytes)
{
    if (!shield || shield->device == INVALID_HANDLE_VALUE)
        return FALSE;

    DWORD local = 0;
    BOOL ok = DeviceIoControl(shield->device, code, (LPVOID)in, in_size,
                              out, out_size, &local, NULL);
    if (bytes)
        *bytes = local;
    return ok;
}

BOOL ShieldOpen(SHIELD* shield)
{
    if (!shield)
        return FALSE;

    shield->device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    return shield->device != INVALID_HANDLE_VALUE;
}

VOID ShieldClose(SHIELD* shield)
{
    if (shield && shield->device != INVALID_HANDLE_VALUE)
    {
        CloseHandle(shield->device);
        shield->device = INVALID_HANDLE_VALUE;
    }
}

BOOL ShieldPing(SHIELD* shield, MC_PING* ping)
{
    if (!ping)
        return FALSE;

    MC_PING request;
    request.magic = MC_MAGIC;
    request.version = MC_VERSION;
    request.build = 0;
    request.flags = 0;

    DWORD bytes = 0;
    if (!McCall(shield, MC_IOCTL_PING, &request, sizeof(request), &request, sizeof(request), &bytes))
        return FALSE;
    if (bytes < sizeof(request) || request.magic != MC_MAGIC)
        return FALSE;

    *ping = request;
    return TRUE;
}

BOOL ShieldRead(SHIELD* shield, uint32_t pid, uint64_t address, void* buffer, uint32_t size)
{
    if (!buffer || size == 0 || size > MC_MAX_COPY)
        return FALSE;

    MC_REQUEST request;
    request.pid = pid;
    request.write = 0;
    request.address = address;
    request.size = size;

    DWORD bytes = 0;
    return McCall(shield, MC_IOCTL_COPY, &request, sizeof(request), buffer, size, &bytes)
        && bytes == size;
}

BOOL ShieldWrite(SHIELD* shield, uint32_t pid, uint64_t address, const void* buffer, uint32_t size)
{
    if (!buffer || size == 0 || size > MC_MAX_COPY)
        return FALSE;

    size_t total = sizeof(MC_REQUEST) + size;
    uint8_t* block = (uint8_t*)malloc(total);
    if (!block)
        return FALSE;

    MC_REQUEST* request = (MC_REQUEST*)block;
    request->pid = pid;
    request->write = 1;
    request->address = address;
    request->size = size;
    memcpy(block + sizeof(MC_REQUEST), buffer, size);

    BOOL ok = McCall(shield, MC_IOCTL_COPY, block, (DWORD)total, NULL, 0, NULL);
    free(block);
    return ok;
}

BOOL ShieldWalk(SHIELD* shield, uint32_t pid, MC_MODULE* modules, uint32_t capacity, uint32_t* count)
{
    if (!modules || capacity == 0 || !count)
        return FALSE;

    size_t header = sizeof(MC_MODULE_LIST) - sizeof(MC_MODULE);
    size_t total = header + (size_t)capacity * sizeof(MC_MODULE);
    MC_MODULE_LIST* list = (MC_MODULE_LIST*)malloc(total);
    if (!list)
        return FALSE;

    MC_PID request = { pid, 0 };
    DWORD bytes = 0;
    BOOL ok = McCall(shield, MC_IOCTL_WALK, &request, sizeof(request), list, (DWORD)total, &bytes);
    if (ok)
    {
        uint32_t found = list->count < capacity ? list->count : capacity;
        memcpy(modules, list->modules, (size_t)found * sizeof(MC_MODULE));
        *count = found;
    }

    free(list);
    return ok;
}

BOOL ShieldHideRange(SHIELD* shield, uint32_t pid, uint64_t base, uint64_t size)
{
    MC_RANGE range = { pid, 0, base, size };
    return McCall(shield, MC_IOCTL_HIDE_RANGE, &range, sizeof(range), NULL, 0, NULL);
}

BOOL ShieldUnhideRange(SHIELD* shield, uint32_t pid, uint64_t base, uint64_t size)
{
    MC_RANGE range = { pid, 0, base, size };
    return McCall(shield, MC_IOCTL_UNHIDE_RANGE, &range, sizeof(range), NULL, 0, NULL);
}

BOOL ShieldHideModule(SHIELD* shield, uint32_t pid, uint64_t base, uint64_t size)
{
    MC_RANGE range = { pid, 0, base, size };
    return McCall(shield, MC_IOCTL_HIDE_MODULE, &range, sizeof(range), NULL, 0, NULL);
}

BOOL ShieldHideProcess(SHIELD* shield, uint32_t pid)
{
    MC_PID request = { pid, 0 };
    return McCall(shield, MC_IOCTL_HIDE_PROCESS, &request, sizeof(request), NULL, 0, NULL);
}

BOOL ShieldShowProcess(SHIELD* shield, uint32_t pid)
{
    MC_PID request = { pid, 0 };
    return McCall(shield, MC_IOCTL_SHOW_PROCESS, &request, sizeof(request), NULL, 0, NULL);
}

BOOL ShieldProtect(SHIELD* shield, uint32_t pid, uint32_t client_pid)
{
    MC_PID request = { pid, client_pid };
    return McCall(shield, MC_IOCTL_PROTECT, &request, sizeof(request), NULL, 0, NULL);
}

BOOL ShieldCloak(SHIELD* shield)
{
    return McCall(shield, MC_IOCTL_CLOAK, NULL, 0, NULL, 0, NULL);
}

BOOL ShieldHideDriver(SHIELD* shield)
{
    return McCall(shield, MC_IOCTL_HIDE_DRIVER, NULL, 0, NULL, 0, NULL);
}
