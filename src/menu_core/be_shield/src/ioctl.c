// ioctl.c — C11, Windows x64: one handler per control code, every buffer length checked before use.
#include "drv.h"

static NTSTATUS McIoctlWithProcess(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information,
                                   NTSTATUS (*verb)(PEPROCESS, ULONG64, ULONG64), BOOLEAN uses_size)
{
    UNREFERENCED_PARAMETER(information);

    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_RANGE))
        return STATUS_BUFFER_TOO_SMALL;

    MC_RANGE* range = (MC_RANGE*)irp->AssociatedIrp.SystemBuffer;
    PEPROCESS process = NULL;
    NTSTATUS status = McLookupProcess(range->pid, &process);
    if (!NT_SUCCESS(status))
        return status;

    status = verb(process, range->base, uses_size ? range->size : 0);
    McReleaseProcess(process);
    return status;
}

// Exported ground truth for the build-pinned table: the kernel itself answers
// where the PEB and the image name are, so the table can be checked on the
// running build instead of trusted.
NTSYSAPI PUCHAR NTAPI PsGetProcessImageFileName(PEPROCESS Process);

ULONG McOffsetFailures(VOID)
{
    PEPROCESS process = PsGetCurrentProcess();
    ULONG failed = 0;

    if ((HANDLE)(ULONG_PTR)PsGetProcessId(process) !=
        *(HANDLE*)((PUCHAR)process + MC_EPROCESS_UNIQUE_PROCESS_ID))
        failed |= 1u;

    if (PsGetProcessPeb(process) != *(PVOID*)((PUCHAR)process + MC_EPROCESS_PEB))
        failed |= 2u;

    {
        PUCHAR expected = PsGetProcessImageFileName(process);
        PUCHAR field = (PUCHAR)process + MC_EPROCESS_IMAGE_FILE_NAME;
        BOOLEAN same = expected != NULL;
        for (ULONG i = 0; same && i < 15; i++)
        {
            same = expected[i] == field[i];
            if (expected[i] == 0)
                break;
        }
        if (!same)
            failed |= 4u;
    }

    return failed;
}

NTSTATUS McIoctlSelftest(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_SELFTEST) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_SELFTEST))
        return STATUS_BUFFER_TOO_SMALL;

    MC_SELFTEST* test = (MC_SELFTEST*)irp->AssociatedIrp.SystemBuffer;
    if (test->magic != MC_MAGIC)
        return STATUS_REVISION_MISMATCH;

    const ULONG failed = McOffsetFailures();
    test->checks = 3;
    test->failed = failed;
    test->detail = failed == 0 ? 1u : 0u;
    *information = sizeof(MC_SELFTEST);
    return STATUS_SUCCESS;
}

NTSTATUS McIoctlPing(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_PING) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_PING))
        return STATUS_BUFFER_TOO_SMALL;

    MC_PING* ping = (MC_PING*)irp->AssociatedIrp.SystemBuffer;
    // A client from any supported build may ping: the ABI is additive, and
    // a resident driver outlives the binaries around it. The reply carries
    // the driver's own version so the client can see which one answered.
    // Lower bound only. A newer client is allowed through: each IOCTL it asks
    // for either exists or comes back STATUS_INVALID_DEVICE_REQUEST, which is
    // a per-call fact instead of a session-wide refusal.
    if (ping->magic != MC_MAGIC || ping->version < MC_VERSION_MIN)
        return STATUS_REVISION_MISMATCH;

    RTL_OSVERSIONINFOW version = {0};
    version.dwOSVersionInfoSize = sizeof(version);
    const NTSTATUS versionStatus = RtlGetVersion(&version);

    // Build the driver is actually running on, not the build the offset table
    // was pinned to. Bit 0 reports whether the two agree; every offset in
    // win_offsets.h is build-specific, and a mismatch is the caller's signal.
    // Every successful open is counted. A device that answered once and then
    // vanished leaves Pings below the number of opens the client made.
    McWriteStatus(L"Pings", (ULONG)InterlockedIncrement(&g_Mc.PingCount));

    ping->version = MC_VERSION;
    ping->build = NT_SUCCESS(versionStatus) ? (ULONG)version.dwBuildNumber : MC_OS_BUILD;
    ping->flags = (McOffsetFailures() == 0) ? 1u : 0u;
    if (g_Mc.SecureDevice)
        ping->flags |= 2u;
    *information = sizeof(MC_PING);
    return STATUS_SUCCESS;
}

NTSTATUS McIoctlCopy(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    ULONG input = stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG output = stack->Parameters.DeviceIoControl.OutputBufferLength;

    if (input < sizeof(MC_REQUEST))
        return STATUS_BUFFER_TOO_SMALL;

    MC_REQUEST* request = (MC_REQUEST*)irp->AssociatedIrp.SystemBuffer;
    // Snapshot the header: a read copy lands in the same buffered system buffer.
    ULONG pid = request->pid;
    ULONG write = request->write;
    ULONG64 address = request->address;
    ULONG64 size = request->size;

    if (size == 0 || size > MC_MAX_COPY)
        return STATUS_INVALID_PARAMETER;
    if (address >= MC_USER_MAX || address + size < address)
        return STATUS_INVALID_PARAMETER;

    if (write)
    {
        if (input < sizeof(MC_REQUEST) + (ULONG)size)
            return STATUS_BUFFER_TOO_SMALL;
    }
    else if (output < size)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    PEPROCESS process = NULL;
    NTSTATUS status = McLookupProcess(pid, &process);
    if (!NT_SUCCESS(status))
        return status;

    PVOID buffer = write
        ? (PVOID)((PUCHAR)irp->AssociatedIrp.SystemBuffer + sizeof(MC_REQUEST))
        : irp->AssociatedIrp.SystemBuffer;

    status = McCopyMemory(process, address, buffer, (SIZE_T)size, write != 0);
    McReleaseProcess(process);

    if (NT_SUCCESS(status) && !write)
        *information = (ULONG_PTR)size;
    return status;
}

NTSTATUS McIoctlWalk(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    ULONG input = stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG output = stack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG header = (ULONG)FIELD_OFFSET(MC_MODULE_LIST, modules);

    if (input < sizeof(MC_PID))
        return STATUS_BUFFER_TOO_SMALL;
    if (output < header + sizeof(MC_MODULE))
        return STATUS_BUFFER_TOO_SMALL;

    MC_PID* pid = (MC_PID*)irp->AssociatedIrp.SystemBuffer;
    PEPROCESS process = NULL;
    NTSTATUS status = McLookupProcess(pid->pid, &process);
    if (!NT_SUCCESS(status))
        return status;

    MC_MODULE_LIST* list = (MC_MODULE_LIST*)irp->AssociatedIrp.SystemBuffer;
    ULONG capacity = (ULONG)((output - header) / sizeof(MC_MODULE));
    ULONG count = 0;

    status = McWalkModules(process, list->modules, capacity, &count);
    McReleaseProcess(process);

    if (!NT_SUCCESS(status))
        return status;

    list->capacity = capacity;
    list->count = count;
    *information = header + (ULONG_PTR)count * sizeof(MC_MODULE);
    return STATUS_SUCCESS;
}

NTSTATUS McIoctlHideRange(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    return McIoctlWithProcess(irp, stack, information, McHideRange, TRUE);
}

NTSTATUS McIoctlUnhideRange(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    return McIoctlWithProcess(irp, stack, information, McUnhideRange, TRUE);
}

NTSTATUS McIoctlHideModule(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    return McIoctlWithProcess(irp, stack, information, McHideModule, TRUE);
}

NTSTATUS McIoctlHideProcess(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_PID))
        return STATUS_BUFFER_TOO_SMALL;

    MC_PID* pid = (MC_PID*)irp->AssociatedIrp.SystemBuffer;
    PEPROCESS process = NULL;
    NTSTATUS status = McLookupProcess(pid->pid, &process);
    if (!NT_SUCCESS(status))
        return status;

    status = McHideProcess(process);
    McReleaseProcess(process);
    UNREFERENCED_PARAMETER(information);
    return status;
}

NTSTATUS McIoctlShowProcess(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_PID))
        return STATUS_BUFFER_TOO_SMALL;

    MC_PID* pid = (MC_PID*)irp->AssociatedIrp.SystemBuffer;
    PEPROCESS process = NULL;
    NTSTATUS status = McLookupProcess(pid->pid, &process);
    if (!NT_SUCCESS(status))
        return status;

    status = McShowProcess(process);
    McReleaseProcess(process);
    UNREFERENCED_PARAMETER(information);
    return status;
}

NTSTATUS McIoctlProtect(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_PID))
        return STATUS_BUFFER_TOO_SMALL;

    MC_PID* pid = (MC_PID*)irp->AssociatedIrp.SystemBuffer;
    UNREFERENCED_PARAMETER(information);
    return McProtect(pid->pid, pid->client_pid);
}

NTSTATUS McIoctlCloak(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    UNREFERENCED_PARAMETER(irp);
    UNREFERENCED_PARAMETER(stack);
    UNREFERENCED_PARAMETER(information);

    NTSTATUS status = McCloak();
    if (NT_SUCCESS(status))
        McHideDevice();
    return status;
}

NTSTATUS McIoctlHideDriver(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    UNREFERENCED_PARAMETER(irp);
    UNREFERENCED_PARAMETER(stack);
    UNREFERENCED_PARAMETER(information);

    // Unlink the KLDR entry but keep the device reachable, so the loader can
    // still inject. The menu's final cloak deletes the symlink afterwards.
    return McCloak();
}

NTSTATUS McIoctlPublish(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    UNREFERENCED_PARAMETER(irp);
    UNREFERENCED_PARAMETER(stack);
    UNREFERENCED_PARAMETER(information);

    // The caller already holds a handle, so this IOCTL is the only way back to
    // a driver whose names were deleted by McIoctlCloak. The new device answers
    // the same driver object and the same dispatch table.
    return McPublishDevice();
}
