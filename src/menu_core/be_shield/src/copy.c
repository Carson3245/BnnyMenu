// copy.c — C11, Windows x64: MmCopyVirtualMemory in both directions with bounds and a release on every path.
#include "drv.h"

NTSYSAPI NTSTATUS NTAPI MmCopyVirtualMemory(PEPROCESS from_process, PVOID from_address,
                                            PEPROCESS to_process, PVOID to_address,
                                            SIZE_T buffer_size, KPROCESSOR_MODE previous_mode,
                                            PSIZE_T return_size);

NTSTATUS McCopyMemory(PEPROCESS process, ULONG64 address, PVOID buffer, SIZE_T size, BOOLEAN write)
{
    if (!process || !buffer || size == 0)
        return STATUS_INVALID_PARAMETER;
    if (size > MC_MAX_COPY || address >= MC_USER_MAX || address + size < address ||
        address + size > MC_USER_MAX)
        return STATUS_INVALID_PARAMETER;

    SIZE_T copied = 0;
    NTSTATUS status;

    if (write)
    {
        status = MmCopyVirtualMemory(PsGetCurrentProcess(), buffer,
                                     process, (PVOID)(ULONG_PTR)address,
                                     size, KernelMode, &copied);
    }
    else
    {
        status = MmCopyVirtualMemory(process, (PVOID)(ULONG_PTR)address,
                                     PsGetCurrentProcess(), buffer,
                                     size, KernelMode, &copied);
    }

    if (!NT_SUCCESS(status))
        return status;
    return copied == size ? STATUS_SUCCESS : STATUS_PARTIAL_COPY;
}
