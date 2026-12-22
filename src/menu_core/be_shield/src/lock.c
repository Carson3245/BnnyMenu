// lock.c — C11, Windows x64: resident pin for a user range so an unlinked VAD never takes a fault.
#include "drv.h"

NTSTATUS McLockRange(PEPROCESS process, ULONG64 base, ULONG64 size, PMDL* mdl_out)
{
    if (!process || !mdl_out || size == 0 || size > 0xffffffffull)
        return STATUS_INVALID_PARAMETER;
    if (base >= MC_USER_MAX || base + size < base || base + size > MC_USER_MAX)
        return STATUS_INVALID_PARAMETER;

    *mdl_out = NULL;
    PMDL mdl = IoAllocateMdl((PVOID)(ULONG_PTR)base, (ULONG)size, FALSE, FALSE, NULL);
    if (!mdl)
        return STATUS_INSUFFICIENT_RESOURCES;

    NTSTATUS status = STATUS_SUCCESS;
    KAPC_STATE apc;

    KeStackAttachProcess(process, &apc);
    __try
    {
        MmProbeAndLockPages(mdl, UserMode, IoReadAccess);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        status = GetExceptionCode();
    }
    KeUnstackDetachProcess(&apc);

    if (!NT_SUCCESS(status))
    {
        IoFreeMdl(mdl);
        return status;
    }

    *mdl_out = mdl;
    return STATUS_SUCCESS;
}

VOID McUnlockRange(PMDL mdl)
{
    if (!mdl)
        return;

    MmUnlockPages(mdl);
    IoFreeMdl(mdl);
}
