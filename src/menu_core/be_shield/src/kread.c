// kread.c - C11, Windows x64: kernel address-space read and loaded-module table.
//
// Both paths exist for one target: a running anti-cheat driver. Its image is not
// on disk in usable form while it executes and its imports are resolved by name
// at load. The only surface is its memory, so the shield grows a read window
// into kernel virtual space and a module table to find the base and size first.
#include "drv.h"

// SystemModuleInformation. The WDK keeps RTL_PROCESS_MODULES private.
#define MC_SYSTEM_MODULE_INFORMATION 11u

typedef struct _MC_RTL_MODULE
{
    HANDLE Section;
    PVOID MappedBase;
    PVOID ImageBase;
    ULONG ImageSize;
    ULONG Flags;
    USHORT LoadOrderIndex;
    USHORT InitOrderIndex;
    USHORT LoadCount;
    USHORT OffsetToFileName;
    UCHAR FullPathName[256];
} MC_RTL_MODULE;

typedef struct _MC_RTL_MODULES
{
    ULONG NumberOfModules;
    MC_RTL_MODULE Modules[1];
} MC_RTL_MODULES;

NTSYSAPI NTSTATUS NTAPI ZwQuerySystemInformation(ULONG Class, PVOID Buffer,
                                                 ULONG Length, PULONG ReturnLength);

typedef NTSTATUS(NTAPI* MC_COPY_MEMORY)(PVOID Target, PHYSICAL_ADDRESS Source,
                                        SIZE_T Length, ULONG Flags, PSIZE_T Transferred);

#ifndef MM_COPY_MEMORY_VIRTUAL
#define MM_COPY_MEMORY_VIRTUAL 0x00000002u
#endif

static NTSTATUS McCopyVirtual(PVOID target, ULONG64 source, SIZE_T length, SIZE_T* transferred)
{
    static MC_COPY_MEMORY copyRoutine = NULL;

    if (!copyRoutine)
    {
        UNICODE_STRING name;
        RtlInitUnicodeString(&name, L"MmCopyMemory");
        copyRoutine = (MC_COPY_MEMORY)MmGetSystemRoutineAddress(&name);
    }

    if (!copyRoutine)
        return STATUS_PROCEDURE_NOT_FOUND;

    PHYSICAL_ADDRESS address;
    address.QuadPart = (LONGLONG)source;

    return copyRoutine(target, address, length, MM_COPY_MEMORY_VIRTUAL, transferred);
}

static NTSTATUS McQueryModules(MC_RTL_MODULES** out, ULONG* outSize)
{
    ULONG size = 0x40000;
    ULONG needed = 0;

    for (ULONG attempt = 0; attempt < 6; attempt++)
    {
        MC_RTL_MODULES* buffer =
            ExAllocatePool2(POOL_FLAG_NON_PAGED, size, MC_TAG);
        if (!buffer)
            return STATUS_INSUFFICIENT_RESOURCES;

        NTSTATUS status = ZwQuerySystemInformation(MC_SYSTEM_MODULE_INFORMATION,
                                                   buffer, size, &needed);
        if (NT_SUCCESS(status))
        {
            *out = buffer;
            *outSize = size;
            return STATUS_SUCCESS;
        }

        ExFreePoolWithTag(buffer, MC_TAG);

        if (status != STATUS_INFO_LENGTH_MISMATCH &&
            status != STATUS_BUFFER_TOO_SMALL)
            return status;

        size = needed ? needed + 0x8000 : size * 2;
    }

    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS McIoctlKlist(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    const ULONG outLength = stack->Parameters.DeviceIoControl.OutputBufferLength;
    const ULONG header = FIELD_OFFSET(MC_KMODULE_LIST, modules);

    if (outLength < header + sizeof(MC_KMODULE))
        return STATUS_BUFFER_TOO_SMALL;

    MC_KMODULE_LIST* list = (MC_KMODULE_LIST*)irp->AssociatedIrp.SystemBuffer;
    const ULONG capacity = (outLength - header) / sizeof(MC_KMODULE);

    MC_RTL_MODULES* modules = NULL;
    ULONG bytes = 0;
    NTSTATUS status = McQueryModules(&modules, &bytes);
    if (!NT_SUCCESS(status))
        return status;

    list->capacity = capacity;
    list->total = modules->NumberOfModules;
    list->count = 0;

    for (ULONG i = 0; i < modules->NumberOfModules && list->count < capacity; i++)
    {
        MC_RTL_MODULE* source = &modules->Modules[i];
        MC_KMODULE* target = &list->modules[list->count];

        target->base = (ULONG64)source->ImageBase;
        target->size = source->ImageSize;
        target->flags = source->Flags;
        target->reserved = 0;

        const char* name = (const char*)source->FullPathName;
        if (source->OffsetToFileName < sizeof(source->FullPathName))
            name += source->OffsetToFileName;

        ULONG length = 0;
        while (name[length] && length < sizeof(target->name) - 1)
        {
            target->name[length] = name[length];
            length++;
        }
        target->name[length] = 0;

        list->count++;
    }

    ExFreePoolWithTag(modules, MC_TAG);

    *information = header + (ULONG)list->count * sizeof(MC_KMODULE);
    return STATUS_SUCCESS;
}

NTSTATUS McIoctlKread(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information)
{
    const ULONG inLength = stack->Parameters.DeviceIoControl.InputBufferLength;
    const ULONG outLength = stack->Parameters.DeviceIoControl.OutputBufferLength;

    if (inLength < sizeof(MC_KREAD) || outLength < sizeof(MC_KREAD))
        return STATUS_BUFFER_TOO_SMALL;

    MC_KREAD* request = (MC_KREAD*)irp->AssociatedIrp.SystemBuffer;
    const ULONG64 address = request->address;
    const ULONG64 size = request->size;

    if (address == 0 || size == 0 || size > MC_MAX_KREAD)
        return STATUS_INVALID_PARAMETER;

    if (outLength < sizeof(MC_KREAD) + (ULONG)size)
        return STATUS_BUFFER_TOO_SMALL;

    request->status = STATUS_SUCCESS;
    request->written = 0;

    SIZE_T copied = 0;
    NTSTATUS status = McCopyVirtual((PUCHAR)request + sizeof(MC_KREAD),
                                    address, (SIZE_T)size, &copied);

    request->written = (ULONG)copied;
    request->status = (LONG)status;
    *information = sizeof(MC_KREAD) + (ULONG)copied;

    // A partial copy is still useful data. The per-request status carries the
    // failure; the IRP itself succeeds so the client reads what landed.
    return STATUS_SUCCESS;
}

// Base of the kernel image itself, from the loaded-module table. The anchor
// scan used before this could not work: &PsGetThreadId is the address of the
// import thunk inside this driver, so the scan started at our own image, whose
// export directory is empty. The table names the module directly.
PVOID McKernelImageBase(void)
{
    MC_RTL_MODULES* modules = NULL;
    ULONG size = 0;
    if (!NT_SUCCESS(McQueryModules(&modules, &size)) || !modules)
        return NULL;

    PVOID base = NULL;
    ULONG biggest = 0;
    for (ULONG i = 0; i < modules->NumberOfModules; ++i)
    {
        const MC_RTL_MODULE* module = &modules->Modules[i];
        const char* name = (const char*)module->FullPathName;
        if (module->ImageBase && module->ImageSize > biggest)
        {
            // ntoskrnl is the largest image the loader reports; taking the
            // biggest avoids depending on the path spelling.
            biggest = module->ImageSize;
            base = module->ImageBase;
        }
        (void)name;
    }

    ExFreePoolWithTag(modules, MC_TAG);
    return base;
}