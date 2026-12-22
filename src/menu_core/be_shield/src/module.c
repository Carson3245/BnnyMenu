// module.c — C11, Windows x64: hide a loaded image by removing its VADs first, then its PEB entry.
#include "drv.h"

static VOID McEraseUnicodeString(PUNICODE_STRING string)
{
    if (string->Buffer && string->Length)
        RtlZeroMemory(string->Buffer, string->Length);
    string->Length = 0;
    string->MaximumLength = 0;
}

static NTSTATUS McFindImageSize(PEPROCESS process, ULONG64 base, ULONG64* image_size)
{
    if (!process || !image_size || base == 0)
        return STATUS_INVALID_PARAMETER;

    NTSTATUS status = STATUS_NOT_FOUND;
    *image_size = 0;
    KAPC_STATE apc;

    KeStackAttachProcess(process, &apc);
    __try
    {
        PVOID peb = PsGetProcessPeb(process);
        PVOID ldr = peb ? *(PVOID*)((PUCHAR)peb + MC_PEB_LDR) : NULL;
        if (ldr)
        {
            PLIST_ENTRY head = (PLIST_ENTRY)((PUCHAR)ldr + MC_LDR_IN_LOAD_ORDER);
            PLIST_ENTRY current = head->Flink;
            ULONG visited = 0;

            while (current != head && visited++ < 512)
            {
                PUCHAR entry = (PUCHAR)current;
                PVOID dll_base = *(PVOID*)(entry + MC_LDR_DLL_BASE);

                if ((ULONG64)(ULONG_PTR)dll_base == base)
                {
                    *image_size = *(ULONG*)(entry + MC_LDR_SIZE_OF_IMAGE);
                    status = STATUS_SUCCESS;
                    break;
                }

                current = current->Flink;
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

static NTSTATUS McUnlinkImage(PEPROCESS process, ULONG64 base)
{
    if (!process || base == 0)
        return STATUS_INVALID_PARAMETER;

    NTSTATUS status = STATUS_NOT_FOUND;
    KAPC_STATE apc;

    KeStackAttachProcess(process, &apc);
    __try
    {
        PVOID peb = PsGetProcessPeb(process);
        PVOID ldr = peb ? *(PVOID*)((PUCHAR)peb + MC_PEB_LDR) : NULL;
        if (ldr)
        {
            PLIST_ENTRY head = (PLIST_ENTRY)((PUCHAR)ldr + MC_LDR_IN_LOAD_ORDER);
            PLIST_ENTRY current = head->Flink;
            ULONG visited = 0;

            while (current != head && visited++ < 512)
            {
                PUCHAR entry = (PUCHAR)current;
                PVOID dll_base = *(PVOID*)(entry + MC_LDR_DLL_BASE);

                if ((ULONG64)(ULONG_PTR)dll_base == base)
                {
                    PLIST_ENTRY load = (PLIST_ENTRY)(entry + 0x00);
                    PLIST_ENTRY memory = (PLIST_ENTRY)(entry + 0x10);
                    PLIST_ENTRY init = (PLIST_ENTRY)(entry + 0x20);

                    if (load->Flink != load && load->Blink != load)
                        RemoveEntryList(load);
                    if (memory->Flink != memory && memory->Blink != memory)
                        RemoveEntryList(memory);
                    if (init->Flink != init && init->Blink != init)
                        RemoveEntryList(init);

                    load->Flink = load->Blink = load;
                    memory->Flink = memory->Blink = memory;
                    init->Flink = init->Blink = init;

                    McEraseUnicodeString((PUNICODE_STRING)(entry + MC_LDR_FULL_NAME));
                    McEraseUnicodeString((PUNICODE_STRING)(entry + MC_LDR_BASE_NAME));
                    // Keep DllBase and SizeOfImage so a later FreeLibrary still resolves the entry.

                    status = STATUS_SUCCESS;
                    break;
                }

                current = current->Flink;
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

NTSTATUS McHideModule(PEPROCESS process, ULONG64 base, ULONG64 size)
{
    if (!process || base == 0)
        return STATUS_INVALID_PARAMETER;

    // Hard interlock: no walk, no unlink, no offset arithmetic on a kernel the
    // table was not verified against.
    if (McOffsetFailures() != 0)
        return STATUS_REVISION_MISMATCH;

    if (!McProcessActive(process))
        return STATUS_PROCESS_IS_TERMINATING;

    ULONG64 image_size = size;
    if (image_size == 0)
    {
        NTSTATUS lookup = McFindImageSize(process, base, &image_size);
        if (!NT_SUCCESS(lookup))
            return lookup;
    }

    if (image_size == 0)
        return STATUS_INVALID_VIEW_SIZE;

    image_size = (image_size + MC_PAGE_MASK) & ~MC_PAGE_MASK;

    // Remove the address-space view first; a PEB-only unlink is trivial for a scanner to notice.
    NTSTATUS status = McHideRange(process, base, image_size);
    if (status == STATUS_NOT_SUPPORTED)
        status = STATUS_SUCCESS; // PEB-only profile: no VAD surgery on a live process.
    if (!NT_SUCCESS(status))
        return status;

    // A manual-mapped image has no PEB entry; the VAD hide is then the whole
    // job. Say so instead of reporting success: a quiet success here leaves
    // the caller believing the image is hidden while a module walk still sees
    // it, and the client then cloaks the device for the rest of the session.
    status = McUnlinkImage(process, base);
    if (status == STATUS_NOT_FOUND)
        return STATUS_NOT_FOUND;
    if (!NT_SUCCESS(status))
    {
        McUnhideRange(process, base, image_size);
        return status;
    }

    return STATUS_SUCCESS;
}
