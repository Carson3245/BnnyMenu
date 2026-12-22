// walk.c — C11, Windows x64: one bounded PEB Ldr walk returning base, size and base name per image.
#include "drv.h"

#define MC_WALK_CEILING 512u

NTSTATUS McWalkModules(PEPROCESS process, MC_MODULE* modules, ULONG capacity, ULONG* count)
{
    if (!process || !modules || !count || capacity == 0)
        return STATUS_INVALID_PARAMETER;
    if (!McProcessActive(process))
        return STATUS_PROCESS_IS_TERMINATING;

    *count = 0;
    NTSTATUS status = STATUS_SUCCESS;
    KAPC_STATE apc;

    KeStackAttachProcess(process, &apc);
    __try
    {
        PVOID peb = PsGetProcessPeb(process);
        if (!peb)
        {
            status = STATUS_NOT_FOUND;
        }
        else
        {
            PVOID ldr = *(PVOID*)((PUCHAR)peb + MC_PEB_LDR);
            if (!ldr)
            {
                status = STATUS_NOT_FOUND;
            }
            else
            {
                PLIST_ENTRY head = (PLIST_ENTRY)((PUCHAR)ldr + MC_LDR_IN_LOAD_ORDER);
                PLIST_ENTRY current = head->Flink;
                ULONG found = 0;
                ULONG visited = 0;

                while (current != head && found < capacity && visited++ < MC_WALK_CEILING)
                {
                    PUCHAR entry = (PUCHAR)current; // InLoadOrderLinks is at offset 0
                    PVOID dll_base = *(PVOID*)(entry + MC_LDR_DLL_BASE);
                    ULONG image_size = *(ULONG*)(entry + MC_LDR_SIZE_OF_IMAGE);

                    if (dll_base)
                    {
                        PUNICODE_STRING name = (PUNICODE_STRING)(entry + MC_LDR_BASE_NAME);
                        ULONG bytes = 0;
                        if (name->Buffer && name->Length)
                            bytes = name->Length < 128 ? name->Length : 128;

                        modules[found].base = (ULONG64)(ULONG_PTR)dll_base;
                        modules[found].size = image_size;
                        RtlZeroMemory(modules[found].name, sizeof(modules[found].name));
                        if (bytes)
                            RtlCopyMemory(modules[found].name, name->Buffer, bytes);
                        modules[found].name[63] = 0;
                        found++;
                    }

                    current = current->Flink;
                }

                *count = found;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        status = GetExceptionCode();
    }
    KeUnstackDetachProcess(&apc);

    return status;
}
