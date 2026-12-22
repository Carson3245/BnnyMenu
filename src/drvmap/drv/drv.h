// drv.h — BenchMem kernel-only declarations and build-pinned layout constants.
// Windows 11 25H2 (build 26200), x64.
#pragma once

#include <ntifs.h>
#include "../include/mc_abi.h"

#define MC_TAG 'mBmc'

// User-mode address ceiling and PEB/LDR layout for build 26200. A different
// build needs new EPROCESS->Peb and LDR_DATA_TABLE_ENTRY offsets.
#define MC_OS_BUILD      26200u
#define MC_USER_MAX      0x7fffffff0000ull
#define MC_EPROCESS_PEB  0x2e0u
#define MC_PEB_LDR       0x18u
#define MC_LDR_IN_LOAD   0x10u
#define MC_LDR_DLL_BASE  0x30u
#define MC_LDR_SIZE      0x40u
#define MC_LDR_BASE_NAME 0x58u

NTSTATUS McLookupProcess(ULONG ProcessId, PEPROCESS* Process);
VOID     McReleaseProcess(PEPROCESS Process);

NTSTATUS McReadMemory(PEPROCESS Process, ULONG64 Address, PVOID Buffer, SIZE_T Size, PSIZE_T Copied);
NTSTATUS McWriteMemory(PEPROCESS Process, ULONG64 Address, const VOID* Buffer, SIZE_T Size, PSIZE_T Copied);
NTSTATUS McModuleInfo(PEPROCESS Process, const WCHAR* Name, ULONG64* Base, ULONG64* Size);

NTSTATUS McAllocMemory(PEPROCESS Process, ULONG64* Address, SIZE_T Size, ULONG Protect);
NTSTATUS McFreeMemory(PEPROCESS Process, ULONG64 Address);
NTSTATUS McProtectMemory(PEPROCESS Process, ULONG64 Address, SIZE_T Size, ULONG NewProtect, ULONG* OldProtect);

NTSTATUS McCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp);
NTSTATUS McDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp);
VOID     McUnload(PDRIVER_OBJECT DriverObject);
