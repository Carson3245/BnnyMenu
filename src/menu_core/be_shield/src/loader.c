// loader.c — C11, Windows x64: publish a manual-mapped image in the kernel
// loader tables so object callback registration accepts its routines.
//
// ObRegisterCallbacks verifies every Pre/PostOperation address with
// MiLookupImageForAddress(address, 0x20). The lookup walks MiLoadedModuleTree;
// a manually mapped image has no KLDR_DATA_TABLE_ENTRY there, the lookup
// returns NULL, and the registration is refused with STATUS_ACCESS_DENIED
// (Win32 error 5) before the altitude is ever considered. The fix is to insert
// a loader entry for the mapped range: Flags must carry LDRP_ENTRY_INSERTED
// (0x20), which is the bit the verifier tests.
//
// The tree and list are kernel globals. PsLoadedModuleList and
// PsLoadedModuleResource are exported data; RtlRbInsertNodeEx and
// RtlRbRemoveNode are exported routines. All four are in ntoskrnl.lib, and
// kdmapper resolves the resulting imports by name at map time.
#include "drv.h"

extern LIST_ENTRY PsLoadedModuleList;
extern ERESOURCE PsLoadedModuleResource;

// RTL_RB_TREE is not declared by the WDK headers used for this build; only the
// Root field is read by the insertion and removal routines.
typedef struct _MC_RB_TREE
{
    PRTL_BALANCED_NODE Root;
} MC_RB_TREE, *PMC_RB_TREE;

NTSYSAPI VOID NTAPI RtlRbInsertNodeEx(PMC_RB_TREE Tree, PRTL_BALANCED_NODE Parent,
                                      BOOLEAN Right, PRTL_BALANCED_NODE Node);
NTSYSAPI VOID NTAPI RtlRbRemoveNode(PMC_RB_TREE Tree, PRTL_BALANCED_NODE Node);

// KLDR_DATA_TABLE_ENTRY, Win11 26100. The loader tree node is at +0xD0; the
// address lookup reads DllBase at +0x30 and SizeOfImage at +0x40, and the
// callback verifier reads Flags at +0x68.
typedef struct _MC_LDR_ENTRY
{
    LIST_ENTRY InLoadOrderLinks;    // 0x00
    PVOID ExceptionTable;           // 0x10
    ULONG ExceptionTableSize;       // 0x18
    ULONG Spare0;                   // 0x1c
    PVOID GpValue;                  // 0x20
    PVOID NonPagedDebugInfo;        // 0x28
    PVOID DllBase;                  // 0x30
    PVOID EntryPoint;               // 0x38
    ULONG SizeOfImage;              // 0x40
    ULONG Spare1;                   // 0x44
    UNICODE_STRING FullDllName;     // 0x48
    UNICODE_STRING BaseDllName;     // 0x58
    ULONG Flags;                    // 0x68
    USHORT LoadCount;               // 0x6c
    USHORT Spare2;                  // 0x6e
    UCHAR Reserved[0xD0 - 0x70];    // 0x70
    RTL_BALANCED_NODE Node;         // 0xD0
    UCHAR Tail[0x200 - 0xE8];       // 0xE8: MiLockLoadedModule lock/owner
} MC_LDR_ENTRY;

C_ASSERT(FIELD_OFFSET(MC_LDR_ENTRY, DllBase) == 0x30);
C_ASSERT(FIELD_OFFSET(MC_LDR_ENTRY, SizeOfImage) == 0x40);
C_ASSERT(FIELD_OFFSET(MC_LDR_ENTRY, Flags) == 0x68);
C_ASSERT(FIELD_OFFSET(MC_LDR_ENTRY, Node) == 0xD0);
C_ASSERT(sizeof(MC_LDR_ENTRY) == 0x200);

#define MC_LDR_FLAG_INSERTED 0x20u

// Loader names are borrowed for the life of the entry and never freed. They
// are read only when the module tables are enumerated.
static const WCHAR kFullName[] =
    L"\\SystemRoot\\System32\\drivers\\bnny-shield.sys";
static const WCHAR kBaseName[] = L"bnny-shield.sys";

static BOOLEAN McKernelAddress(PVOID address)
{
    return address != NULL && ((ULONG_PTR)address >> 48) == 0xFFFF;
}

static BOOLEAN McModuleNode(PRTL_BALANCED_NODE node)
{
    if (!McKernelAddress(node) || !MmIsAddressValid(node))
        return FALSE;

    const MC_LDR_ENTRY* entry =
        (const MC_LDR_ENTRY*)((const UCHAR*)node - FIELD_OFFSET(MC_LDR_ENTRY, Node));
    if (!MmIsAddressValid((PVOID)entry))
        return FALSE;

    const ULONG64 base = (ULONG64)(ULONG_PTR)entry->DllBase;
    const ULONG size = entry->SizeOfImage;

    return base >= 0xFFFF800000000000ull && size != 0 && size < 0x40000000u;
}

// Walks the tree once to find the insertion point and reject an overlap. The
// loader's own insert routine bugchecks on an overlapping key, so the range is
// checked in full before any pointer is written.
static BOOLEAN McFindInsertPoint(PMC_RB_TREE tree, const MC_LDR_ENTRY* entry,
                                 PRTL_BALANCED_NODE* parent, BOOLEAN* right)
{
    const ULONG64 mine = (ULONG64)(ULONG_PTR)entry->DllBase;
    const ULONG64 mineEnd = mine + entry->SizeOfImage - 1;
    PRTL_BALANCED_NODE node = tree->Root;

    *parent = NULL;
    *right = FALSE;

    while (node != NULL)
    {
        if (!McModuleNode(node))
            return FALSE;

        const MC_LDR_ENTRY* current =
            (const MC_LDR_ENTRY*)((const UCHAR*)node -
                                  FIELD_OFFSET(MC_LDR_ENTRY, Node));
        const ULONG64 base = (ULONG64)(ULONG_PTR)current->DllBase;
        const ULONG64 end = base + current->SizeOfImage - 1;

        if (mineEnd < base)
        {
            *parent = node;
            *right = FALSE;
            node = node->Left;
        }
        else if (mine > end)
        {
            *parent = node;
            *right = TRUE;
            node = node->Right;
        }
        else
        {
            return FALSE; // overlapping range
        }
    }

    return TRUE;
}

// Publishes g_Mc.SelfBase/g_Mc.SelfSize as a loader entry. Called from
// McProtect before ObRegisterCallbacks. Idempotent; a normal load has no range
// and is already present in the tables.
NTSTATUS McLoaderRegister(VOID)
{
    if (g_Mc.LoaderEntry != NULL)
        return STATUS_SUCCESS;

    if (g_Mc.SelfBase == NULL || g_Mc.SelfSize == 0)
    {
        // An I/O manager load already owns a KLDR entry; nothing to publish.
        if (g_Mc.DriverObject != NULL && g_Mc.DriverObject->DriverSection != NULL)
            return STATUS_SUCCESS;
        return STATUS_INVALID_PARAMETER;
    }

    PVOID kernel = McKernelImageBase();
    if (kernel == NULL)
        return STATUS_NOT_FOUND;

    PMC_RB_TREE tree =
        (PMC_RB_TREE)((PUCHAR)kernel + MC_MI_LOADED_MODULE_TREE_RVA);
    if (!McKernelAddress(tree) || !MmIsAddressValid(tree))
        return STATUS_INVALID_ADDRESS;

    // The tree is never empty after boot. A NULL or implausible root means the
    // pinned RVA does not describe this kernel; refuse instead of writing.
    if (tree->Root == NULL || !McModuleNode(tree->Root))
        return STATUS_REVISION_MISMATCH;

    MC_LDR_ENTRY* entry =
        (MC_LDR_ENTRY*)ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(MC_LDR_ENTRY), MC_TAG);
    if (entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(entry, sizeof(*entry));
    entry->DllBase = g_Mc.SelfBase;
    entry->SizeOfImage = g_Mc.SelfSize;
    entry->Flags = MC_LDR_FLAG_INSERTED;
    RtlInitUnicodeString(&entry->FullDllName, kFullName);
    RtlInitUnicodeString(&entry->BaseDllName, kBaseName);

    PRTL_BALANCED_NODE parent = NULL;
    BOOLEAN right = FALSE;
    NTSTATUS status = STATUS_CONFLICTING_ADDRESSES;

    ExAcquireResourceExclusiveLite(&PsLoadedModuleResource, TRUE);

    if (McModuleNode(tree->Root) &&
        McFindInsertPoint(tree, entry, &parent, &right))
    {
        InsertTailList(&PsLoadedModuleList, &entry->InLoadOrderLinks);
        RtlRbInsertNodeEx(tree, parent, right, &entry->Node);
        status = STATUS_SUCCESS;
    }

    ExReleaseResourceLite(&PsLoadedModuleResource);

    if (!NT_SUCCESS(status))
    {
        ExFreePoolWithTag(entry, MC_TAG);
        return status;
    }

    g_Mc.LoaderEntry = entry;
    g_Mc.LoaderTree = tree;

    McWriteStatus(L"LoaderBase", (ULONG)((ULONG_PTR)g_Mc.SelfBase >> 12));
    McWriteStatus(L"LoaderSize", g_Mc.SelfSize);
    return STATUS_SUCCESS;
}

VOID McLoaderUnregister(VOID)
{
    MC_LDR_ENTRY* entry = (MC_LDR_ENTRY*)g_Mc.LoaderEntry;
    if (entry == NULL)
        return;

    ExAcquireResourceExclusiveLite(&PsLoadedModuleResource, TRUE);
    if (!IsListEmpty(&entry->InLoadOrderLinks))
        RemoveEntryList(&entry->InLoadOrderLinks);
    RtlRbRemoveNode((PMC_RB_TREE)g_Mc.LoaderTree, &entry->Node);
    ExReleaseResourceLite(&PsLoadedModuleResource);

    g_Mc.LoaderEntry = NULL;
    g_Mc.LoaderTree = NULL;
    ExFreePoolWithTag(entry, MC_TAG);
}
