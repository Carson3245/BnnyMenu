// mem.c — process lookup, cross-process copy, module walk, user-memory verbs.
// C11, x64. Handles for virtual-memory operations are kernel handles opened on
// the looked-up EPROCESS, so user-mode handle stripping never sees them.
#include "drv.h"

// Exported by ntoskrnl; absent from the trimmed WDK headers used here.
NTSYSAPI NTSTATUS NTAPI MmCopyVirtualMemory(PEPROCESS FromProcess, PVOID FromAddress,
                                            PEPROCESS ToProcess, PVOID ToAddress,
                                            SIZE_T BufferSize, KPROCESSOR_MODE PreviousMode,
                                            PSIZE_T ReturnSize);

NTSYSAPI NTSTATUS NTAPI ZwProtectVirtualMemory(HANDLE ProcessHandle, PVOID* BaseAddress,
                                               PSIZE_T RegionSize, ULONG NewProtect,
                                               PULONG OldProtect);

NTSTATUS McLookupProcess(ULONG ProcessId, PEPROCESS* Process)
{
    if (Process == NULL || ProcessId == 0)
        return STATUS_INVALID_PARAMETER;

    *Process = NULL;
    return PsLookupProcessByProcessId((HANDLE)(ULONG_PTR)ProcessId, Process);
}

VOID McReleaseProcess(PEPROCESS Process)
{
    if (Process != NULL)
        ObDereferenceObject(Process);
}

static BOOLEAN McValidRange(ULONG64 Address, ULONG64 Size)
{
    return Address != 0 && Size != 0 && Size <= MC_MAX_TRANSFER &&
           Address < MC_USER_MAX && Address + Size >= Address &&
           Address + Size <= MC_USER_MAX;
}

static BOOLEAN McValidProtection(ULONG Protect)
{
    switch (Protect)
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

static NTSTATUS McOpenKernelHandle(PEPROCESS Process, PHANDLE Handle)
{
    return ObOpenObjectByPointer(Process, OBJ_KERNEL_HANDLE, NULL, PROCESS_ALL_ACCESS,
                                 *PsProcessType, KernelMode, Handle);
}

static NTSTATUS McCopy(PEPROCESS Process, ULONG64 Address, PVOID Buffer, SIZE_T Size,
                       BOOLEAN Write, PSIZE_T Copied)
{
    if (Process == NULL || Buffer == NULL || Size == 0 || Copied == NULL)
        return STATUS_INVALID_PARAMETER;

    *Copied = 0;
    if (!McValidRange(Address, Size))
        return STATUS_INVALID_PARAMETER;

    NTSTATUS status;
    if (Write)
    {
        status = MmCopyVirtualMemory(PsGetCurrentProcess(), Buffer, Process,
                                     (PVOID)(ULONG_PTR)Address, Size, KernelMode, Copied);
    }
    else
    {
        status = MmCopyVirtualMemory(Process, (PVOID)(ULONG_PTR)Address,
                                     PsGetCurrentProcess(), Buffer, Size, KernelMode, Copied);
    }

    if (!NT_SUCCESS(status))
        return status;

    return (*Copied == Size) ? STATUS_SUCCESS : STATUS_PARTIAL_COPY;
}

NTSTATUS McReadMemory(PEPROCESS Process, ULONG64 Address, PVOID Buffer, SIZE_T Size, PSIZE_T Copied)
{
    return McCopy(Process, Address, Buffer, Size, FALSE, Copied);
}

NTSTATUS McWriteMemory(PEPROCESS Process, ULONG64 Address, const VOID* Buffer, SIZE_T Size, PSIZE_T Copied)
{
    return McCopy(Process, Address, (PVOID)Buffer, Size, TRUE, Copied);
}

static BOOLEAN McNameMatches(const WCHAR* Candidate, ULONG CandidateChars, const WCHAR* Wanted)
{
    ULONG wantedChars = 0;

    while (Wanted[wantedChars] != L'\0')
        wantedChars++;

    if (wantedChars == 0 || CandidateChars < wantedChars)
        return FALSE;

    for (ULONG i = 0; i < wantedChars; i++)
    {
        WCHAR a = Candidate[CandidateChars - wantedChars + i];
        WCHAR b = Wanted[i];

        if (a >= L'a' && a <= L'z')
            a = (WCHAR)(a - L'a' + L'A');
        if (b >= L'a' && b <= L'z')
            b = (WCHAR)(b - L'a' + L'A');

        if (a != b)
            return FALSE;
    }

    return TRUE;
}

NTSTATUS McModuleInfo(PEPROCESS Process, const WCHAR* Name, ULONG64* Base, ULONG64* Size)
{
    if (Process == NULL || Base == NULL || Size == NULL)
        return STATUS_INVALID_PARAMETER;

    *Base = 0;
    *Size = 0;

    ULONG wantedChars = 0;
    if (Name != NULL)
    {
        while (wantedChars < MC_MAX_MODULE && Name[wantedChars] != L'\0')
            wantedChars++;

        if (wantedChars >= MC_MAX_MODULE)
            return STATUS_INVALID_PARAMETER;
    }

    BOOLEAN mainImage = (wantedChars == 0);
    NTSTATUS status = STATUS_NOT_FOUND;
    KAPC_STATE state;

    KeStackAttachProcess(Process, &state);
    __try
    {
        PUCHAR peb = *(PUCHAR*)((PUCHAR)Process + MC_EPROCESS_PEB);
        PUCHAR ldr = (peb != NULL) ? *(PUCHAR*)(peb + MC_PEB_LDR) : NULL;

        if (ldr != NULL)
        {
            PLIST_ENTRY head = (PLIST_ENTRY)(ldr + MC_LDR_IN_LOAD);
            PLIST_ENTRY link = head->Flink;
            ULONG visited = 0;

            while (link != head && visited++ < 1024)
            {
                PUCHAR entry = (PUCHAR)link; // InLoadOrderLinks sits at offset 0
                PVOID dllBase = *(PVOID*)(entry + MC_LDR_DLL_BASE);

                if (dllBase != NULL)
                {
                    BOOLEAN hit = mainImage;

                    if (!hit)
                    {
                        UNICODE_STRING* baseName = (UNICODE_STRING*)(entry + MC_LDR_BASE_NAME);
                        if (baseName->Buffer != NULL && baseName->Length >= sizeof(WCHAR) &&
                            (baseName->Length & (sizeof(WCHAR) - 1)) == 0 &&
                            baseName->Length <= 520)
                        {
                            hit = McNameMatches(baseName->Buffer, baseName->Length / sizeof(WCHAR), Name);
                        }
                    }

                    if (hit)
                    {
                        *Base = (ULONG64)(ULONG_PTR)dllBase;
                        *Size = (ULONG64)*(ULONG*)(entry + MC_LDR_SIZE);
                        status = STATUS_SUCCESS;
                        break;
                    }
                }

                link = link->Flink;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        status = GetExceptionCode();
    }
    KeUnstackDetachProcess(&state);

    return status;
}

NTSTATUS McAllocMemory(PEPROCESS Process, ULONG64* Address, SIZE_T Size, ULONG Protect)
{
    if (Process == NULL || Address == NULL || Size == 0 || Size > MC_MAX_TRANSFER)
        return STATUS_INVALID_PARAMETER;

    if (Protect == 0)
        Protect = PAGE_READWRITE;
    if (!McValidProtection(Protect))
        return STATUS_INVALID_PARAMETER;

    HANDLE handle = NULL;
    NTSTATUS status = McOpenKernelHandle(Process, &handle);
    if (!NT_SUCCESS(status))
        return status;

    PVOID base = NULL;
    SIZE_T region = Size;

    status = ZwAllocateVirtualMemory(handle, &base, 0, &region, MEM_COMMIT | MEM_RESERVE, Protect);
    ZwClose(handle);

    if (NT_SUCCESS(status))
        *Address = (ULONG64)(ULONG_PTR)base;

    return status;
}

NTSTATUS McFreeMemory(PEPROCESS Process, ULONG64 Address)
{
    if (Process == NULL || Address == 0 || Address >= MC_USER_MAX)
        return STATUS_INVALID_PARAMETER;

    HANDLE handle = NULL;
    NTSTATUS status = McOpenKernelHandle(Process, &handle);
    if (!NT_SUCCESS(status))
        return status;

    PVOID base = (PVOID)(ULONG_PTR)Address;
    SIZE_T region = 0;

    status = ZwFreeVirtualMemory(handle, &base, &region, MEM_RELEASE);
    ZwClose(handle);
    return status;
}

NTSTATUS McProtectMemory(PEPROCESS Process, ULONG64 Address, SIZE_T Size, ULONG NewProtect, ULONG* OldProtect)
{
    if (Process == NULL || Address == 0 || Size == 0 || Size > MC_MAX_TRANSFER)
        return STATUS_INVALID_PARAMETER;
    if (!McValidRange(Address, Size) || !McValidProtection(NewProtect))
        return STATUS_INVALID_PARAMETER;

    HANDLE handle = NULL;
    NTSTATUS status = McOpenKernelHandle(Process, &handle);
    if (!NT_SUCCESS(status))
        return status;

    PVOID base = (PVOID)(ULONG_PTR)Address;
    SIZE_T region = Size;
    ULONG old = 0;

    status = ZwProtectVirtualMemory(handle, &base, &region, NewProtect, &old);
    ZwClose(handle);

    if (NT_SUCCESS(status) && OldProtect != NULL)
        *OldProtect = old;

    return status;
}
