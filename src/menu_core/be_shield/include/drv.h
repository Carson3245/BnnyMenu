// drv.h — C11, Windows x64: driver state, build-pinned VAD layout and internal prototypes.
#pragma once
#include <ntifs.h>
#include <ntstrsafe.h>
#include "shared.h"
#include "win_offsets.h"

#define MC_TAG 'ShBn'
#define MC_MAX_VADS 16

typedef struct _MC_MMVAD
{
    RTL_BALANCED_NODE VadNode;   // 0x00
    ULONG StartingVpn;           // 0x18
    ULONG EndingVpn;             // 0x1c
    UCHAR StartingVpnHigh;       // 0x20
    UCHAR EndingVpnHigh;         // 0x21
    UCHAR CommitChargeHigh;      // 0x22
    UCHAR Spare;                 // 0x23
    LONG ReferenceCount;         // 0x24
    ULONG_PTR PushLock;          // 0x28
    ULONG LongFlags;             // 0x30
    ULONG CommitCharge;          // 0x34
    PVOID EventList;             // 0x38
} MC_MMVAD;

C_ASSERT(sizeof(MC_MMVAD) == MC_MMVAD_SHORT_SIZE);

typedef struct _MC_HIDDEN_VAD
{
    PVOID Vad;
    ULONG OriginalFlags;
} MC_HIDDEN_VAD;

typedef struct _MC_HIDDEN_RANGE
{
    LIST_ENTRY Link;
    PEPROCESS Process;
    ULONG64 Base;
    ULONG64 Size;
    PMDL Mdl;
    ULONG VadCount;
    MC_HIDDEN_VAD Vads[MC_MAX_VADS];
} MC_HIDDEN_RANGE;

typedef struct _MC_HIDDEN_PROCESS
{
    LIST_ENTRY Link;
    PEPROCESS Process;
    LIST_ENTRY SavedLinks;
} MC_HIDDEN_PROCESS;

typedef struct _MC_STATE
{
    PDRIVER_OBJECT DriverObject;
    PDEVICE_OBJECT DeviceObject;
    BOOLEAN SymlinkCreated;
    BOOLEAN Cloaked;
    BOOLEAN NotifyRegistered;
    BOOLEAN SecureDevice;
    LONG PingCount;
    PVOID ObRegistration;
    ULONG ProtectedPid;
    ULONG ClientPid;
    PVOID SelfBase;      // manual-map image range, from the mapper entry args
    ULONG SelfSize;
    PVOID LoaderEntry;   // KLDR_DATA_TABLE_ENTRY published by loader.c
    PVOID LoaderTree;    // MiLoadedModuleTree address used for the insert
    FAST_MUTEX Lock;
    LIST_ENTRY HiddenRanges;
    LIST_ENTRY HiddenProcesses;
} MC_STATE;

extern MC_STATE g_Mc;

NTSTATUS McLookupProcess(ULONG pid, PEPROCESS* process);
VOID McReleaseProcess(PEPROCESS process);
BOOLEAN McProcessActive(PEPROCESS process);

// Exported by ntoskrnl but absent from the WDK headers. The PEB is read
// through this accessor instead of the build-pinned EPROCESS field, so the
// module walk and the PEB unlink do not depend on the kernel build.
NTSYSAPI PVOID NTAPI PsGetProcessPeb(PEPROCESS Process);
NTSTATUS McCopyMemory(PEPROCESS process, ULONG64 address, PVOID buffer, SIZE_T size, BOOLEAN write);

// A process reference plus a kernel handle for it. Shared by every route that
// needs to read or write the target: handles opened with OBJ_KERNEL_HANDLE
// never pass through the target's object callbacks.
typedef struct _MC_KERNEL_HANDLES
{
    PEPROCESS Process;
    HANDLE ProcessHandle;
} MC_KERNEL_HANDLES;

NTSTATUS McOpenKernelProcess(ULONG pid, ACCESS_MASK access, MC_KERNEL_HANDLES* handles);
VOID McCloseKernelProcess(MC_KERNEL_HANDLES* handles);
NTSTATUS McWalkModules(PEPROCESS process, MC_MODULE* modules, ULONG capacity, ULONG* count);

NTSTATUS McVadCollect(PEPROCESS process, ULONG64 base, ULONG64 size, PVOID* vads, ULONG* count);
VOID McVadRemove(PEPROCESS process, PVOID* vads, ULONG count);
VOID McVadRestore(PEPROCESS process, PVOID* vads, ULONG count);
NTSTATUS McLockRange(PEPROCESS process, ULONG64 base, ULONG64 size, PMDL* mdl);
VOID McUnlockRange(PMDL mdl);

NTSTATUS McHideRange(PEPROCESS process, ULONG64 base, ULONG64 size);
NTSTATUS McUnhideRange(PEPROCESS process, ULONG64 base, ULONG64 size);
VOID McUnhideAll(VOID);
VOID McDropRanges(PEPROCESS process);
NTSTATUS McHideModule(PEPROCESS process, ULONG64 base, ULONG64 size);

NTSTATUS McHideProcess(PEPROCESS process);
NTSTATUS McShowProcess(PEPROCESS process);
VOID McShowAllProcesses(VOID);
VOID McForgetProcess(PEPROCESS process);

NTSTATUS McProtect(ULONG pid, ULONG clientPid);
VOID McUnprotect(VOID);
NTSTATUS McLoaderRegister(VOID);
VOID McLoaderUnregister(VOID);
NTSTATUS McCloak(VOID);
VOID McHideDevice(VOID);
NTSTATUS McPublishDevice(VOID);

NTSTATUS McDispatch(PDEVICE_OBJECT device, PIRP irp);
NTSTATUS McCreateClose(PDEVICE_OBJECT device, PIRP irp);
VOID McUnload(PDRIVER_OBJECT driver);
VOID McProcessNotify(PEPROCESS process, HANDLE pid, PPS_CREATE_NOTIFY_INFO info);

NTSTATUS McIoctlPing(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlSelftest(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
ULONG McOffsetFailures(VOID);
VOID McWriteStatus(PCWSTR name, ULONG value);
NTSTATUS McIoctlCopy(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlWalk(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlHideRange(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlUnhideRange(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlHideModule(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlHideProcess(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlShowProcess(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlProtect(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlCloak(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlAlloc(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlFree(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlMemProtect(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlKlist(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlKread(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlExec(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlThread(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlHijack(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlResolve(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
NTSTATUS McIoctlPublish(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);

// Base of the loaded kernel image, from SystemModuleInformation.
PVOID McKernelImageBase(void);
NTSTATUS McIoctlHideDriver(PIRP irp, PIO_STACK_LOCATION stack, ULONG_PTR* information);
