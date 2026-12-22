// exec.c — C11, Windows x64: kernel-side allocation and user-APC execution.
// Every handle here is a kernel handle, so the target's Ob callbacks (BEDaisy,
// anti-cheat handle stripping) never see the caller and cannot remove VM rights.
#include "drv.h"

NTSYSAPI NTSTATUS NTAPI ZwProtectVirtualMemory(HANDLE ProcessHandle, PVOID* BaseAddress,
                                               PSIZE_T RegionSize, ULONG NewProtect,
                                               PULONG OldProtect);
NTSYSAPI NTSTATUS NTAPI ZwGetNextThread(HANDLE ProcessHandle, HANDLE ThreadHandle,
                                        ACCESS_MASK DesiredAccess, ULONG HandleAttributes,
                                        ULONG Flags, PHANDLE NewThreadHandle);
NTKERNELAPI BOOLEAN KeAlertThread(PKTHREAD Thread, KPROCESSOR_MODE AlertMode);
NTKERNELAPI HANDLE NTAPI PsGetThreadId(PETHREAD Thread);

// The trimmed WDK package omits the APC type declarations even though
// ntoskrnl exports the routines; declare the documented ABI here.
typedef enum _KAPC_ENVIRONMENT
{
    OriginalApcEnvironment,
    AttachedApcEnvironment,
    CurrentApcEnvironment,
    InsertApcEnvironment
} KAPC_ENVIRONMENT;

typedef VOID (NTAPI *PKNORMAL_ROUTINE)(PVOID NormalContext, PVOID SystemArgument1,
                                       PVOID SystemArgument2);
typedef VOID (NTAPI *PKKERNEL_ROUTINE)(PKAPC Apc, PKNORMAL_ROUTINE* NormalRoutine,
                                       PVOID* NormalContext, PVOID* SystemArgument1,
                                       PVOID* SystemArgument2);
typedef VOID (NTAPI *PKRUNDOWN_ROUTINE)(PKAPC Apc);

NTKERNELAPI VOID KeInitializeApc(PKAPC Apc, PKTHREAD Thread, KAPC_ENVIRONMENT Environment,
                                 PKKERNEL_ROUTINE KernelRoutine, PKRUNDOWN_ROUTINE RundownRoutine,
                                 PKNORMAL_ROUTINE NormalRoutine, KPROCESSOR_MODE ProcessorMode,
                                 PVOID NormalContext);
NTKERNELAPI BOOLEAN KeInsertQueueApc(PKAPC Apc, PVOID SystemArgument1, PVOID SystemArgument2,
                                     KPRIORITY Increment);

// Not in the trimmed WDK headers; exported by ntoskrnl.
typedef VOID (NTAPI *MC_THREAD_START)(PVOID Parameter);
NTSYSAPI NTSTATUS NTAPI RtlCreateUserThread(HANDLE ProcessHandle,
                                            PSECURITY_DESCRIPTOR SecurityDescriptor,
                                            BOOLEAN CreateSuspended, ULONG StackZeroBits,
                                            SIZE_T StackReserve, SIZE_T StackCommit,
                                            MC_THREAD_START StartAddress, PVOID Parameter,
                                            PHANDLE ThreadHandle, PCLIENT_ID ClientId);

NTSTATUS McOpenKernelProcess(ULONG pid, ACCESS_MASK access, MC_KERNEL_HANDLES* handles)
{
    if (!handles)
        return STATUS_INVALID_PARAMETER;

    handles->Process = NULL;
    handles->ProcessHandle = NULL;

    NTSTATUS status = McLookupProcess(pid, &handles->Process);
    if (!NT_SUCCESS(status))
        return status;

    status = ObOpenObjectByPointer(handles->Process, OBJ_KERNEL_HANDLE, NULL, access,
                                   *PsProcessType, KernelMode, &handles->ProcessHandle);
    if (!NT_SUCCESS(status))
    {
        McReleaseProcess(handles->Process);
        handles->Process = NULL;
        return status;
    }

    return STATUS_SUCCESS;
}

VOID McCloseKernelProcess(MC_KERNEL_HANDLES* handles)
{
    if (handles->ProcessHandle)
    {
        ZwClose(handles->ProcessHandle);
        handles->ProcessHandle = NULL;
    }
    if (handles->Process)
    {
        McReleaseProcess(handles->Process);
        handles->Process = NULL;
    }
}

static BOOLEAN McValidProtection(ULONG protect)
{
    switch (protect)
    {
    case PAGE_READONLY:
    case PAGE_READWRITE:
    case PAGE_EXECUTE:
    case PAGE_EXECUTE_READ:
    case PAGE_EXECUTE_READWRITE:
    case PAGE_WRITECOPY:
    case PAGE_EXECUTE_WRITECOPY:
        return TRUE;
    default:
        return FALSE;
    }
}

NTSTATUS McIoctlAlloc(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_ALLOC) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_ALLOC))
        return STATUS_BUFFER_TOO_SMALL;

    MC_ALLOC* request = (MC_ALLOC*)irp->AssociatedIrp.SystemBuffer;
    if (request->size == 0 || request->size > 0x40000000ull || !McValidProtection(request->protect))
        return STATUS_INVALID_PARAMETER;

    MC_KERNEL_HANDLES handles;
    NTSTATUS status = McOpenKernelProcess(request->pid, PROCESS_ALL_ACCESS, &handles);
    if (!NT_SUCCESS(status))
        return status;

    PVOID base = (PVOID)(ULONG_PTR)request->address;
    SIZE_T size = (SIZE_T)request->size;

    status = ZwAllocateVirtualMemory(handles.ProcessHandle, &base, 0, &size,
                                     MEM_COMMIT | MEM_RESERVE, request->protect);
    if (NT_SUCCESS(status))
    {
        request->address = (ULONG64)(ULONG_PTR)base;
        request->size = size;
        *information = sizeof(MC_ALLOC);
    }

    McCloseKernelProcess(&handles);
    return status;
}

NTSTATUS McIoctlFree(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_RANGE))
        return STATUS_BUFFER_TOO_SMALL;

    MC_RANGE* request = (MC_RANGE*)irp->AssociatedIrp.SystemBuffer;
    if (request->base == 0 || request->base >= MC_USER_MAX)
        return STATUS_INVALID_PARAMETER;

    MC_KERNEL_HANDLES handles;
    NTSTATUS status = McOpenKernelProcess(request->pid, PROCESS_ALL_ACCESS, &handles);
    if (!NT_SUCCESS(status))
        return status;

    PVOID base = (PVOID)(ULONG_PTR)request->base;
    SIZE_T size = 0;
    status = ZwFreeVirtualMemory(handles.ProcessHandle, &base, &size, MEM_RELEASE);
    if (NT_SUCCESS(status))
        *information = 0;

    McCloseKernelProcess(&handles);
    return status;
}

NTSTATUS McIoctlMemProtect(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_ALLOC) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_ALLOC))
        return STATUS_BUFFER_TOO_SMALL;

    MC_ALLOC* request = (MC_ALLOC*)irp->AssociatedIrp.SystemBuffer;
    if (request->address == 0 || request->size == 0 ||
        request->address + request->size < request->address ||
        request->address + request->size > MC_USER_MAX ||
        !McValidProtection(request->protect))
        return STATUS_INVALID_PARAMETER;

    MC_KERNEL_HANDLES handles;
    NTSTATUS status = McOpenKernelProcess(request->pid, PROCESS_ALL_ACCESS, &handles);
    if (!NT_SUCCESS(status))
        return status;

    PVOID base = (PVOID)(ULONG_PTR)request->address;
    SIZE_T size = (SIZE_T)request->size;
    ULONG old = 0;

    status = ZwProtectVirtualMemory(handles.ProcessHandle, &base, &size, request->protect, &old);
    if (NT_SUCCESS(status))
        *information = sizeof(MC_ALLOC);

    McCloseKernelProcess(&handles);
    return status;
}

// Step tags survive in the returned status when the run does not complete,
// so the loader can identify the exact failing stage without new ABI fields.
#define MC_STEP_FAIL(step) ((NTSTATUS)(0xE0000000u | ((ULONG)(step) & 0xFFu)))

static VOID McApcKernelRoutine(PKAPC Apc, PKNORMAL_ROUTINE* NormalRoutine,
                               PVOID* NormalContext, PVOID* SystemArgument1,
                               PVOID* SystemArgument2)
{
    UNREFERENCED_PARAMETER(NormalRoutine);
    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ExFreePoolWithTag(Apc, MC_TAG);
}

static VOID McApcRundownRoutine(PKAPC Apc)
{
    ExFreePoolWithTag(Apc, MC_TAG);
}

// Queue a user APC whose normal routine is the loader's trampoline. The
// trampoline moves the APC parameter into R12 and calls the entry stub, so
// the same StubData layout works for both delivery paths. No thread context
// is read or written, which is what the anti-cheat blocks.
static NTSTATUS McApcOne(MC_KERNEL_HANDLES* handles, HANDLE thread_handle,
                         const MC_EXEC* request, uint32_t* completed, uint32_t* stage,
                         uint32_t* thread_id)
{
    ULONG step = 1;
    PETHREAD thread = NULL;
    NTSTATUS status = ObReferenceObjectByHandle(thread_handle, THREAD_QUERY_LIMITED_INFORMATION,
                                                *PsThreadType, KernelMode, (PVOID*)&thread, NULL);
    if (!NT_SUCCESS(status))
        return MC_STEP_FAIL(step);

    if (PsGetThreadProcess(thread) != handles->Process)
    {
        ObDereferenceObject(thread);
        return MC_STEP_FAIL(2);
    }

    if (thread_id)
        *thread_id = (uint32_t)(ULONG_PTR)PsGetThreadId(thread);

    *stage = 0;
    if (request->stage_address)
    {
        ULONG zero = 0;
        McCopyMemory(handles->Process, request->stage_address, &zero, sizeof(zero), TRUE);
    }

    step = 3;
    KAPC* apc = (KAPC*)ExAllocatePoolWithTag(NonPagedPool, sizeof(KAPC), MC_TAG);
    if (!apc)
    {
        ObDereferenceObject(thread);
        return MC_STEP_FAIL(step);
    }

    KeInitializeApc(apc, (PKTHREAD)thread, OriginalApcEnvironment, McApcKernelRoutine,
                    McApcRundownRoutine, (PKNORMAL_ROUTINE)(ULONG_PTR)request->stub,
                    UserMode, (PVOID)(ULONG_PTR)request->data);

    step = 4;
    if (!KeInsertQueueApc(apc, NULL, NULL, 0))
    {
        ExFreePoolWithTag(apc, MC_TAG);
        ObDereferenceObject(thread);
        return MC_STEP_FAIL(step);
    }

    step = 5;
    KeAlertThread((PKTHREAD)thread, UserMode);

    LARGE_INTEGER interval;
    interval.QuadPart = -5 * 10 * 1000; // 5 ms

    const ULONG timeout = request->timeout_ms ? request->timeout_ms : 600;
    const ULONG iterations = timeout / 5;
    BOOLEAN started = FALSE;

    step = 6;
    for (ULONG i = 0; i < iterations; ++i)
    {
        ULONG value = 0;
        if (NT_SUCCESS(McCopyMemory(handles->Process, request->flag, &value,
                                    sizeof(value), FALSE)) &&
            value != 0)
        {
            *completed = TRUE;
            break;
        }

        if ((i % 5) == 0 && request->stage_address)
        {
            ULONG entry_stage = 0;
            if (NT_SUCCESS(McCopyMemory(handles->Process, request->stage_address,
                                        &entry_stage, sizeof(entry_stage), FALSE)))
            {
                *stage = entry_stage;
                if (entry_stage >= 1)
                    started = TRUE;
            }
        }

        // A thread in a non-alertable wait costs 100 ms, not the full
        // timeout. Once the APC starts, wait it out.
        if (!started && (i + 1) * 5 >= 100)
            break;

        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    }

    if (!*completed && request->stage_address)
    {
        ULONG entry_stage = 0;
        if (NT_SUCCESS(McCopyMemory(handles->Process, request->stage_address,
                                    &entry_stage, sizeof(entry_stage), FALSE)))
            *stage = entry_stage;
    }

    ObDereferenceObject(thread);

    if (*completed)
        return STATUS_SUCCESS;
    return MC_STEP_FAIL(step);
}

NTSTATUS McIoctlExec(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_EXEC) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_EXEC))
        return STATUS_BUFFER_TOO_SMALL;
    MC_EXEC* request = (MC_EXEC*)irp->AssociatedIrp.SystemBuffer;
    if (request->thread_count > MC_MAX_TIDS ||
        request->stub == 0 || request->stack == 0 || request->data == 0 || request->flag == 0)
        return STATUS_INVALID_PARAMETER;

    request->completed = 0;
    request->stage = 0;
    request->thread_count = 0;
    request->last_status = 0;
    request->enum_status = 0;

    MC_KERNEL_HANDLES handles;
    NTSTATUS status = McOpenKernelProcess(request->pid, PROCESS_ALL_ACCESS, &handles);
    if (!NT_SUCCESS(status))
        return status;

    // Toolhelp is filtered by the anti-cheat, so enumerate the target's
    // threads with NtGetNextThread and ignore the caller's stale snapshot.
    // The API keeps the previous thread referenced, so a thread exiting
    // during the walk cannot free a list entry under us.
    HANDLE current = NULL;
    ULONG index = 0;

    for (;;)
    {
        HANDLE next = NULL;
        NTSTATUS next_status = ZwGetNextThread(handles.ProcessHandle, current,
                                               THREAD_QUERY_LIMITED_INFORMATION,
                                               OBJ_KERNEL_HANDLE, 0, &next);
        if (current)
        {
            ZwClose(current);
            current = NULL;
        }
        if (!NT_SUCCESS(next_status))
        {
            request->enum_status = (uint32_t)next_status;
            break;
        }

        current = next;
        request->thread_index = index;

        uint32_t tid = 0;
        NTSTATUS apc_status = McApcOne(&handles, current, request, &request->completed,
                                       &request->stage, &tid);
        // Keep the first thread's result: later entries are often worker or
        // terminating threads and hide the real failure.
        if (index == 0)
            request->last_status = (uint32_t)apc_status;
        if (index < MC_MAX_TIDS)
            request->tids[index] = tid;
        ++index;
        request->thread_count = index;

        // Safety net for a malformed enumerator stream.
        if (index >= 4096)
            break;

        if (request->completed || request->stage >= 2)
            break;
    }

    if (current)
        ZwClose(current);

    McCloseKernelProcess(&handles);

    // Always complete successfully: the I/O manager only copies the buffered
    // request back on success, and the loader needs stage/thread_index/status
    // even when the APC did not finish. `completed` carries the result.
    *information = sizeof(MC_EXEC);
    return STATUS_SUCCESS;
}

// Kernel-created user thread. The APC path needs an alertable thread, and a
// game process can spend minutes without one. This path creates the thread
// outright and waits on the same completion flag.
NTSTATUS McIoctlThread(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_EXEC) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_EXEC))
        return STATUS_BUFFER_TOO_SMALL;

    MC_EXEC* request = (MC_EXEC*)irp->AssociatedIrp.SystemBuffer;
    if (request->stub == 0 || request->data == 0 || request->flag == 0)
        return STATUS_INVALID_PARAMETER;

    request->completed = 0;
    request->stage = 0;
    request->thread_count = 0;
    request->last_status = 0;

    MC_KERNEL_HANDLES handles;
    NTSTATUS status = McOpenKernelProcess(request->pid, PROCESS_ALL_ACCESS, &handles);
    if (!NT_SUCCESS(status))
        return status;

    HANDLE thread = NULL;
    CLIENT_ID client = {0};
    status = RtlCreateUserThread(handles.ProcessHandle, NULL, FALSE, 0, 0, 0,
                                 (MC_THREAD_START)(ULONG_PTR)request->stub,
                                 (PVOID)(ULONG_PTR)request->data, &thread, &client);
    request->last_status = (uint32_t)status;

    if (NT_SUCCESS(status))
    {
        request->thread_count = 1;
        request->tids[0] = (uint32_t)(ULONG_PTR)client.UniqueThread;

        const ULONG timeout = request->timeout_ms ? request->timeout_ms : 10000;
        LARGE_INTEGER interval;
        interval.QuadPart = -5 * 10 * 1000; // 5 ms

        for (ULONG i = 0; i < timeout / 5; ++i)
        {
            ULONG value = 0;
            if (NT_SUCCESS(McCopyMemory(handles.Process, request->flag, &value,
                                        sizeof(value), FALSE)) && value != 0)
            {
                request->completed = TRUE;
                break;
            }
            KeDelayExecutionThread(KernelMode, FALSE, &interval);
        }

        ZwClose(thread);
    }

    McCloseKernelProcess(&handles);
    *information = sizeof(MC_EXEC);
    return STATUS_SUCCESS;
}

