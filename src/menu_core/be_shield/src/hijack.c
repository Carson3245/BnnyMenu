// hijack.c -- C11, Windows x64: run a stub on a thread that already exists.
//
// An APC queued to every openable thread never ran on this target, and a thread
// created at the stub address never executed its first instruction. This route
// needs neither: suspend a running thread, point RIP at the stub, resume, wait
// for the stub's flag, restore the saved CONTEXT.
//
// Every call here is a direct import. An earlier version resolved the addresses
// by walking the kernel image's export directory; that scan used an interior
// pointer into this driver as its anchor, read a wrong table, and faulted, which
// on a manual map is a bugcheck. The PE loader resolves imports and faults
// never.
#include "drv.h"

NTKERNELAPI HANDLE NTAPI PsGetThreadId(PETHREAD Thread);
NTKERNELAPI PEPROCESS NTAPI PsGetThreadProcess(PETHREAD Thread);
NTSYSAPI NTSTATUS NTAPI ZwGetNextThread(HANDLE ProcessHandle, HANDLE ThreadHandle,
                                        ACCESS_MASK DesiredAccess, ULONG HandleAttributes,
                                        ULONG Flags, PHANDLE NewThreadHandle);
NTSYSAPI NTSTATUS NTAPI ZwSuspendThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount);
NTSYSAPI NTSTATUS NTAPI ZwResumeThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount);
NTKERNELAPI NTSTATUS NTAPI PsLookupThreadByThreadId(HANDLE ThreadId, PETHREAD* Thread);
NTKERNELAPI NTSTATUS NTAPI PsGetContextThread(PETHREAD Thread, PCONTEXT ThreadContext,
                                              KPROCESSOR_MODE Mode);
NTKERNELAPI NTSTATUS NTAPI PsSetContextThread(PETHREAD Thread, PCONTEXT ThreadContext,
                                              KPROCESSOR_MODE Mode);

// Step codes written to MC_EXEC.steps and reported to the injector:
//   1 lookup refused      2 not this process    3 already suspended
//   4 kernel handle       5 stub left in flight 6 pool exhausted
//   7 get-context refused 8 set-context refused 9 context not restored
#define MC_STEP_LOOKUP 1
#define MC_STEP_FOREIGN 2
#define MC_STEP_HELD 3
#define MC_STEP_HANDLE 4
#define MC_STEP_INFLIGHT 5
#define MC_STEP_POOL 6
#define MC_STEP_GET 7
#define MC_STEP_SET 8
#define MC_STEP_UNRESTORED 9

// Runs the stub on one thread. *step names the call that refused, so a failure
// is a number the injector prints rather than a silent miss.
static NTSTATUS McHijackOne(MC_KERNEL_HANDLES* handles, MC_EXEC* request, PVOID contextPage,
                            uint32_t tid, uint32_t* completed, uint32_t* stage, uint32_t* step)
{
    *step = 0;

    PETHREAD target = NULL;
    NTSTATUS status = PsLookupThreadByThreadId((HANDLE)(ULONG_PTR)tid, &target);
    if (!NT_SUCCESS(status) || !target)
    {
        *step = MC_STEP_LOOKUP;
        return status;
    }

    if (PsGetThreadProcess(target) != handles->Process)
    {
        ObDereferenceObject(target);
        *step = MC_STEP_FOREIGN;
        return STATUS_INVALID_PARAMETER;
    }

    // Kernel handle for a thread object already owned: no name lookup, so no
    // access callback in the target decides whether this succeeds.
    HANDLE opened = NULL;
    status = ObOpenObjectByPointer(target, OBJ_KERNEL_HANDLE, NULL, THREAD_SUSPEND_RESUME,
                                   *PsThreadType, KernelMode, &opened);
    if (!NT_SUCCESS(status) || !opened)
    {
        ObDereferenceObject(target);
        *step = MC_STEP_HANDLE;
        return status;
    }

    ULONG previous = 0;
    status = ZwSuspendThread(opened, &previous);
    if (!NT_SUCCESS(status) || previous != 0)
    {
        if (NT_SUCCESS(status))
            ZwResumeThread(opened, NULL);  // it was already suspended; leave it that way
        ZwClose(opened);
        ObDereferenceObject(target);
        *step = MC_STEP_HELD;
        return STATUS_ABANDONED;
    }

    CONTEXT* saved = (CONTEXT*)ExAllocatePoolWithTag(NonPagedPool, sizeof(CONTEXT), MC_TAG);
    if (!saved)
    {
        ZwResumeThread(opened, NULL);
        ZwClose(opened);
        ObDereferenceObject(target);
        *step = MC_STEP_POOL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    // The CONTEXT buffer has to live in the target. UserMode makes the context
    // calls range-check their argument as a user address, and a pool pointer
    // fails that check with STATUS_ACCESS_VIOLATION. KernelMode is refused for
    // a non-system thread with STATUS_UNSUCCESSFUL. A page in the target plus an
    // attach around the calls is the combination that works.
    KAPC_STATE apc;
    CONTEXT* userCtx = (CONTEXT*)contextPage;

    KeStackAttachProcess(handles->Process, &apc);
    RtlZeroMemory(userCtx, sizeof(CONTEXT));
    userCtx->ContextFlags = CONTEXT_FULL;
    status = PsGetContextThread(target, userCtx, UserMode);
    if (NT_SUCCESS(status))
        *saved = *userCtx;
    KeUnstackDetachProcess(&apc);

    if (!NT_SUCCESS(status))
    {
        ExFreePoolWithTag(saved, MC_TAG);
        ZwResumeThread(opened, NULL);
        ZwClose(opened);
        ObDereferenceObject(target);
        *step = MC_STEP_GET;
        return status;
    }

    KeStackAttachProcess(handles->Process, &apc);
    *userCtx = *saved;
    userCtx->Rip = (DWORD64)request->stub;
    userCtx->Rcx = (DWORD64)request->data;
    status = PsSetContextThread(target, userCtx, UserMode);
    KeUnstackDetachProcess(&apc);

    if (!NT_SUCCESS(status))
    {
        ExFreePoolWithTag(saved, MC_TAG);
        ZwResumeThread(opened, NULL);
        ZwClose(opened);
        ObDereferenceObject(target);
        *step = MC_STEP_SET;
        return status;
    }

    // The stage byte carries the maximum across the whole walk, so the value
    // left by an earlier thread must not be read as this one starting. Capture
    // it before the resume and compare after.
    const ULONG stageBefore = *stage;
    ZwResumeThread(opened, NULL);

    // Timed on the cycle counter. KeQuerySystemTime only moves on a clock
    // interrupt, so a five-millisecond budget measured against it expires on
    // the first iteration that lands after a tick, and the context is restored
    // before the thread ever executes. __rdtsc is a register read.
    //
    // Short window by default: a thread parked in a kernel wait is abandoned
    // and the next one is tried. If the stage byte moves during an attempt the
    // thread is running the stub, and the window extends to two seconds so the
    // loader is not pulled out of its own call.
    const ULONGLONG cyclesPerMs = 3000000ull;  // conservative nominal TSC floor
    ULONGLONG budget = 5ull * cyclesPerMs;
    if (request->timeout_ms && request->timeout_ms < 10)
        budget = (ULONGLONG)request->timeout_ms * cyclesPerMs;
    const ULONGLONG extended = 2000ull * cyclesPerMs;
    const ULONGLONG tscStart = __rdtsc();

    for (;;)
    {
        ULONG value = 0;
        if (NT_SUCCESS(McCopyMemory(handles->Process, request->flag, &value, sizeof(value),
                                    FALSE)) &&
            value != 0)
        {
            *completed = TRUE;
            break;
        }

        if (request->stage_address)
        {
            ULONG entry = 0;
            if (NT_SUCCESS(McCopyMemory(handles->Process, request->stage_address, &entry,
                                        sizeof(entry), FALSE)))
                *stage = entry;
        }

        if (*stage > stageBefore && budget < extended)
            budget = extended;

        if ((__rdtsc() - tscStart) >= budget)
            break;

        for (int spin = 0; spin < 1000; ++spin)
            YieldProcessor();
    }

    // A thread whose stage byte moved is executing the stub. Wait for the flag
    // with a real budget: DllMain returning is the flag, and a cold DLL behind
    // it can take seconds when the loader lock is contended. The old version
    // gave up after two seconds and returned with the thread still parked at
    // the stub's spin epilogue. The spin never unwinds, so that thread was lost
    // for the life of the process - a frozen game if it was one the frame or
    // the audio needed. There is one exit below, and it restores.
    if (*stage > stageBefore && !*completed)
    {
        const ULONGLONG flagStart = __rdtsc();
        const ULONGLONG flagBudget = 10000ull * cyclesPerMs;
        for (;;)
        {
            ULONG value = 0;
            if (NT_SUCCESS(McCopyMemory(handles->Process, request->flag, &value, sizeof(value),
                                        FALSE)) &&
                value != 0)
            {
                *completed = TRUE;
                break;
            }
            if ((__rdtsc() - flagStart) >= flagBudget)
                break;
            for (int spin = 0; spin < 1000; ++spin)
                YieldProcessor();
        }
    }

    // Put the thread back. Retried, because a single failed suspend used to
    // leave the thread parked at the stub forever - a frozen loading screen.
    // A thread that was already suspended keeps its own suspension.
    //
    // RIP decides. Inside the stub page the thread is at the spin epilogue and
    // can be rewound safely. Outside it the thread is still inside a call the
    // stub made (LoadLibraryA, DllMain); rewinding that one would abandon the
    // call and leave the loader lock held by a thread that no longer exists on
    // that stack. That thread is left to finish and reported as in flight, and
    // the injector waits on the flag instead of hammering a second route.
    BOOLEAN restored = FALSE;
    for (int attempt = 0; attempt < 8 && !restored; ++attempt)
    {
        ULONG again = 0;
        if (NT_SUCCESS(ZwSuspendThread(opened, &again)) && again == 0)
        {
            BOOLEAN ours = FALSE;
            KeStackAttachProcess(handles->Process, &apc);
            RtlZeroMemory(userCtx, sizeof(CONTEXT));
            userCtx->ContextFlags = CONTEXT_FULL;
            if (NT_SUCCESS(PsGetContextThread(target, userCtx, UserMode)))
            {
                if (userCtx->Rip >= request->stub && userCtx->Rip < request->stub + 0x1000)
                    ours = TRUE;

                if (ours)
                {
                    *userCtx = *saved;
                    PsSetContextThread(target, userCtx, UserMode);
                }
            }
            KeUnstackDetachProcess(&apc);

            ZwResumeThread(opened, NULL);
            if (ours)
            {
                restored = TRUE;
            }
            else
            {
                *step = MC_STEP_INFLIGHT;
                break;
            }
        }
        else
        {
            for (int spin = 0; spin < 5000; ++spin)
                YieldProcessor();
        }
    }

    if (!restored && *step != MC_STEP_INFLIGHT)
        *step = MC_STEP_UNRESTORED;

    ExFreePoolWithTag(saved, MC_TAG);
    ZwClose(opened);
    ObDereferenceObject(target);
    return STATUS_SUCCESS;
}

// Walks the target's threads and tries the stub on each. The walk is bounded by
// wall time and by attempt count: an unbounded walk is a walk that never
// returns, and the game gets its threads back in every case.
NTSTATUS McIoctlHijack(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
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
    request->enum_status = 0;
    for (int i = 0; i < 12; ++i)
        request->steps[i] = 0;

    MC_KERNEL_HANDLES handles;
    NTSTATUS status = McOpenKernelProcess(request->pid, PROCESS_ALL_ACCESS, &handles);
    if (!NT_SUCCESS(status))
        return status;

    // One page in the target, reused for every thread.
    PVOID contextPage = NULL;
    SIZE_T contextSize = 0x1000;
    status = ZwAllocateVirtualMemory(handles.ProcessHandle, &contextPage, 0, &contextSize,
                                     MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(status) || !contextPage)
    {
        McCloseKernelProcess(&handles);
        return NT_SUCCESS(status) ? STATUS_INSUFFICIENT_RESOURCES : status;
    }

    HANDLE current = NULL;
    ULONG index = 0;
    BOOLEAN first = TRUE;

    LARGE_INTEGER walkStart;
    KeQuerySystemTime(&walkStart);

    for (;;)
    {
        LARGE_INTEGER walkNow;
        KeQuerySystemTime(&walkNow);
        if ((walkNow.QuadPart - walkStart.QuadPart) >= 8000ll * 10000 ||
            request->steps[10] >= 96)
        {
            request->steps[11] = 0x00000102;  // STATUS_TIMEOUT
            break;
        }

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
            // Not enum_status: that field carries the step of the first
            // attempt, and overwriting it turned every report into 0x8000001A
            // (STATUS_NO_MORE_ENTRIES, the end of the walk).
            request->steps[11] = (uint32_t)next_status;
            break;
        }

        current = next;
        request->thread_index = index;

        PETHREAD enumerated = NULL;
        if (!NT_SUCCESS(ObReferenceObjectByHandle(current, THREAD_QUERY_LIMITED_INFORMATION,
                                                  *PsThreadType, KernelMode, (PVOID*)&enumerated,
                                                  NULL)))
        {
            ++index;
            request->thread_count = index;
            continue;
        }

        const uint32_t tid = (uint32_t)(ULONG_PTR)PsGetThreadId(enumerated);
        ObDereferenceObject(enumerated);

        // Thread 0 is the process's main thread. Taking it parks the window
        // pump and the watchdog sees the stall.
        ++index;
        request->thread_count = index;
        if (index == 1)
            continue;

        if (index - 1 < MC_MAX_TIDS)
            request->tids[index - 1] = tid;

        uint32_t step = 0;
        NTSTATUS one = McHijackOne(&handles, request, contextPage, tid, &request->completed,
                                   &request->stage, &step);
        ++request->steps[10];
        if (step < 10)
            ++request->steps[step];

        if (first)
        {
            request->last_status = (uint32_t)one;
            request->enum_status = step;
            first = FALSE;
        }

        // Any progress at all ends the walk: a stub that reached its stage
        // byte is either finishing (flag) or running the payload.
        if (request->completed || request->stage >= 1)
            break;

        if (index >= 4096)
            break;
    }

    if (current)
        ZwClose(current);

    contextSize = 0;
    ZwFreeVirtualMemory(handles.ProcessHandle, &contextPage, &contextSize, MEM_RELEASE);

    McCloseKernelProcess(&handles);

    *information = sizeof(MC_EXEC);
    return STATUS_SUCCESS;
}

// Reports the import addresses without touching a thread. These are direct
// imports: the loader resolved them, so this proves the running image is the
// one that was built.
NTSTATUS McIoctlResolve(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(MC_EXEC) ||
        stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(MC_EXEC))
        return STATUS_BUFFER_TOO_SMALL;

    MC_EXEC* request = (MC_EXEC*)irp->AssociatedIrp.SystemBuffer;
    request->completed = 0;
    request->thread_count = 0;

    if (!PsLookupThreadByThreadId || !PsGetContextThread || !PsSetContextThread)
    {
        request->last_status = (uint32_t)STATUS_PROCEDURE_NOT_FOUND;
        request->enum_status = 0x10;  // an import slot is null
        *information = sizeof(MC_EXEC);
        return STATUS_SUCCESS;
    }

    const uint64_t lookup = (uint64_t)&PsLookupThreadByThreadId;
    request->tids[0] = (uint32_t)(lookup >> 32);
    request->tids[1] = (uint32_t)(lookup & 0xFFFFFFFFu);
    request->thread_index = (uint32_t)((uint64_t)&PsGetContextThread & 0xFFFFFFFFu);
    request->last_status = (uint32_t)((uint64_t)&PsSetContextThread & 0xFFFFFFFFu);
    request->completed = 1;
    *information = sizeof(MC_EXEC);
    return STATUS_SUCCESS;
}
