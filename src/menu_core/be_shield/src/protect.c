// protect.c — C11, Windows x64: strip virtual-memory rights from handles opened to the protected process.
#include "drv.h"
#include <intrin.h>

NTSYSAPI VOID NTAPI ObUnRegisterCallbacks(PVOID registration_handle);
NTSYSAPI PUCHAR NTAPI PsGetProcessImageFileName(PEPROCESS Process);

#ifndef PROCESS_VM_OPERATION
#define PROCESS_VM_OPERATION 0x0008
#endif
#ifndef PROCESS_VM_READ
#define PROCESS_VM_READ 0x0010
#endif
#ifndef PROCESS_VM_WRITE
#define PROCESS_VM_WRITE 0x0020
#endif
#ifndef PROCESS_DUP_HANDLE
#define PROCESS_DUP_HANDLE 0x0040
#endif

#define MC_STRIP_ACCESS (PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_DUP_HANDLE)

// Altitudes tried in order. An altitude that another filter already owns makes
// ObRegisterCallbacks fail, and a failed registration means no handle guard at
// all, which is the state that ends in a kick. The first free one wins.
static const WCHAR* const kAltitudes[] = {L"321001", L"321002", L"321003", L"321100"};

// Kept for the life of the registration: the kernel holds these pointers.
static OB_OPERATION_REGISTRATION g_Operation;
static OB_CALLBACK_REGISTRATION g_Registration;

static BOOLEAN McNameStartsWith(const CHAR* name, const CHAR* prefix)
{
    while (*prefix)
    {
        CHAR a = *name++;
        CHAR b = *prefix++;
        if (a >= 'a' && a <= 'z')
            a -= (CHAR)('a' - 'A');
        if (b >= 'a' && b <= 'z')
            b -= (CHAR)('a' - 'A');
        if (a != b)
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN McIsBeProcess(PEPROCESS process)
{
    PUCHAR name = PsGetProcessImageFileName(process);
    if (!name)
        return TRUE; // Cannot name it: allow it. A wrong denial is a kick.

    // BEService is the user-mode scanner. BEDaisy is the kernel driver, listed
    // here so a renamed helper that still carries the BattlEye prefix is left
    // alone as well.
    return McNameStartsWith((const CHAR*)name, "BEService") ||
           McNameStartsWith((const CHAR*)name, "BEDaisy") ||
           McNameStartsWith((const CHAR*)name, "BattlEye");
}

static OB_PREOP_CALLBACK_STATUS McPreOperation(PVOID registration, POB_PRE_OPERATION_INFORMATION info)
{
    UNREFERENCED_PARAMETER(registration);

    if (info->KernelHandle || info->ObjectType != *PsProcessType)
        return OB_PREOP_SUCCESS;

    ULONG target = (ULONG)(ULONG_PTR)PsGetProcessId((PEPROCESS)info->Object);
    if (target != g_Mc.ProtectedPid)
        return OB_PREOP_SUCCESS;

    ULONG caller = (ULONG)(ULONG_PTR)PsGetProcessId(PsGetCurrentProcess());
    if (caller == g_Mc.ClientPid || caller == target)
        return OB_PREOP_SUCCESS;

    // Do not blind BattlEye's own scanner: a denied VM read is itself a kick.
    if (McIsBeProcess(PsGetCurrentProcess()))
        return OB_PREOP_SUCCESS;

    if (info->Operation == OB_OPERATION_HANDLE_CREATE)
        info->Parameters->CreateHandleInformation.DesiredAccess &= ~MC_STRIP_ACCESS;
    else
        info->Parameters->DuplicateHandleInformation.DesiredAccess &= ~MC_STRIP_ACCESS;

    return OB_PREOP_SUCCESS;
}

NTSTATUS McProtect(ULONG pid, ULONG clientPid)
{
    if (pid == 0)
        return STATUS_INVALID_PARAMETER;

    if (g_Mc.ObRegistration)
    {
        g_Mc.ProtectedPid = pid;
        if (clientPid)
            g_Mc.ClientPid = clientPid;
        return STATUS_SUCCESS;
    }

    // ObRegisterCallbacks resolves each routine through MiLoadedModuleTree.
    // A manually mapped image has no entry there and the registration is
    // refused with STATUS_ACCESS_DENIED. Publish the map range first; a driver
    // loaded by the I/O manager is already listed and this is a no-op.
    if (g_Mc.LoaderEntry == NULL)
        McWriteStatus(L"Loader", (ULONG)McLoaderRegister());

    RtlZeroMemory(&g_Operation, sizeof(g_Operation));
    g_Operation.ObjectType = PsProcessType;
    g_Operation.Operations = OB_OPERATION_HANDLE_CREATE | OB_OPERATION_HANDLE_DUPLICATE;
    g_Operation.PreOperation = McPreOperation;

    RtlZeroMemory(&g_Registration, sizeof(g_Registration));
    g_Registration.Version = OB_FLT_REGISTRATION_VERSION;
    g_Registration.OperationRegistrationCount = 1;
    g_Registration.OperationRegistration = &g_Operation;

    NTSTATUS status = STATUS_ACCESS_DENIED;
    for (ULONG i = 0; i < RTL_NUMBER_OF(kAltitudes); i++)
    {
        RtlInitUnicodeString(&g_Registration.Altitude, kAltitudes[i]);
        status = ObRegisterCallbacks(&g_Registration, &g_Mc.ObRegistration);
        if (NT_SUCCESS(status))
            break;

        g_Mc.ObRegistration = NULL;
    }

    if (!NT_SUCCESS(status))
        return status;

    g_Mc.ProtectedPid = pid;
    if (clientPid)
        g_Mc.ClientPid = clientPid;
    return STATUS_SUCCESS;
}

VOID McUnprotect(VOID)
{
    if (g_Mc.ObRegistration)
    {
        ObUnRegisterCallbacks(g_Mc.ObRegistration);
        g_Mc.ObRegistration = NULL;
    }

    g_Mc.ProtectedPid = 0;
}
