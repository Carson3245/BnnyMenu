// vad.c — C11, Windows x64: VAD tree collect, AVL remove and AVL reinsert for a page-aligned range.
#include "drv.h"

// ntoskrnl exports these but the WDK headers keep the AVL node tree private.
typedef struct _MC_AVL_TREE
{
    PRTL_BALANCED_NODE Root;
} MC_AVL_TREE, *PMC_AVL_TREE;

NTSYSAPI VOID NTAPI RtlAvlInsertNodeEx(PMC_AVL_TREE tree, PRTL_BALANCED_NODE parent,
                                       BOOLEAN right_child, PRTL_BALANCED_NODE node);
NTSYSAPI VOID NTAPI RtlAvlRemoveNode(PMC_AVL_TREE tree, PRTL_BALANCED_NODE node);

static ULONG64 McVadStart(MC_MMVAD* vad)
{
    ULONG64 vpn = (ULONG64)vad->StartingVpn | ((ULONG64)vad->StartingVpnHigh << 32);
    return vpn << 12;
}

static ULONG64 McVadEnd(MC_MMVAD* vad)
{
    ULONG64 vpn = (ULONG64)vad->EndingVpn | ((ULONG64)vad->EndingVpnHigh << 32);
    return (vpn << 12) | MC_PAGE_MASK;
}

static VOID McVadWalk(PRTL_BALANCED_NODE node, ULONG depth, ULONG64 base, ULONG64 end,
                      PVOID* vads, ULONG* count, BOOLEAN* partial)
{
    if (!node || depth > 64)
        return;

    MC_MMVAD* vad = (MC_MMVAD*)node;
    ULONG64 start = McVadStart(vad);
    ULONG64 stop = McVadEnd(vad);

    if (stop < base)
    {
        McVadWalk(node->Right, depth + 1, base, end, vads, count, partial);
        return;
    }
    if (start > end)
    {
        McVadWalk(node->Left, depth + 1, base, end, vads, count, partial);
        return;
    }

    ULONG type = (vad->LongFlags & MC_VAD_TYPE_MASK) >> MC_VAD_TYPE_SHIFT;
    BOOLEAN inside = start >= base && stop <= end;
    BOOLEAN usable = type == MC_VAD_TYPE_PRIVATE || type == MC_VAD_TYPE_IMAGE;

    if (!inside || !usable || *count >= MC_MAX_VADS)
        *partial = TRUE;
    else
        vads[(*count)++] = vad;

    McVadWalk(node->Left, depth + 1, base, end, vads, count, partial);
    McVadWalk(node->Right, depth + 1, base, end, vads, count, partial);
}

NTSTATUS McVadCollect(PEPROCESS process, ULONG64 base, ULONG64 size, PVOID* vads, ULONG* count)
{
    if (!process || !vads || !count || size == 0)
        return STATUS_INVALID_PARAMETER;
    if ((base & MC_PAGE_MASK) || (size & MC_PAGE_MASK) || base + size < base ||
        base + size > MC_USER_MAX)
        return STATUS_INVALID_PARAMETER;

    PMC_AVL_TREE tree = (PMC_AVL_TREE)((PUCHAR)process + MC_EPROCESS_VAD_ROOT);
    BOOLEAN partial = FALSE;
    *count = 0;

    McVadWalk(tree->Root, 0, base, base + size - 1, vads, count, &partial);
    if (partial || *count == 0)
        return STATUS_CONFLICTING_ADDRESSES;
    return STATUS_SUCCESS;
}

static VOID McVadInsert(PMC_AVL_TREE tree, MC_MMVAD* vad)
{
    PRTL_BALANCED_NODE parent = NULL;
    PRTL_BALANCED_NODE* link = &tree->Root;
    ULONG64 key = McVadStart(vad);
    BOOLEAN right = FALSE;

    while (*link)
    {
        parent = *link;
        MC_MMVAD* current = (MC_MMVAD*)parent;
        if (key < McVadStart(current))
        {
            link = &parent->Left;
            right = FALSE;
        }
        else
        {
            link = &parent->Right;
            right = TRUE;
        }
    }

    RtlAvlInsertNodeEx(tree, parent, right, &vad->VadNode);
}

VOID McVadRemove(PEPROCESS process, PVOID* vads, ULONG count)
{
    PMC_AVL_TREE tree = (PMC_AVL_TREE)((PUCHAR)process + MC_EPROCESS_VAD_ROOT);
    PULONG64 vad_count = (PULONG64)((PUCHAR)process + MC_EPROCESS_VAD_COUNT);

    for (ULONG i = 0; i < count; i++)
    {
        MC_MMVAD* vad = (MC_MMVAD*)vads[i];
        RtlAvlRemoveNode(tree, &vad->VadNode);
        if (*vad_count)
            (*vad_count)--;
    }

    // A stale hint would point at a node that is no longer in the tree.
    *(PVOID*)((PUCHAR)process + MC_EPROCESS_VAD_HINT) = NULL;
}

VOID McVadRestore(PEPROCESS process, PVOID* vads, ULONG count)
{
    PMC_AVL_TREE tree = (PMC_AVL_TREE)((PUCHAR)process + MC_EPROCESS_VAD_ROOT);
    PULONG64 vad_count = (PULONG64)((PUCHAR)process + MC_EPROCESS_VAD_COUNT);

    for (ULONG i = 0; i < count; i++)
    {
        MC_MMVAD* vad = (MC_MMVAD*)vads[i];
        RtlZeroMemory(&vad->VadNode, sizeof(vad->VadNode));
        McVadInsert(tree, vad);
        (*vad_count)++;
    }

    *(PVOID*)((PUCHAR)process + MC_EPROCESS_VAD_HINT) = NULL;
}
