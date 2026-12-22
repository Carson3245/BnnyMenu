// mc_abi.h — BenchMem shared user/kernel ABI. C11, Windows x64.
#pragma once

#ifdef _KERNEL_MODE
#include <ntddk.h>
#else
#include <windows.h>
#include <winioctl.h>
#endif

#define MC_DEVICE_NAME   L"\\Device\\BenchMem"
#define MC_SYMLINK_NAME  L"\\DosDevices\\BenchMem"
#define MC_DRIVER_NAME   L"\\Driver\\BenchMem"
#define MC_DEVICE_WIN32  L"\\\\.\\BenchMem"

#define MC_VERSION       1u
#define MC_MAGIC         0x424D454Du   // "MEMB", little-endian
#define MC_MAX_TRANSFER  0x00100000u   // 1 MiB per request
#define MC_MAX_MODULE    64            // WCHARs, including the terminator

#define MC_IOCTL_PING    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_BASE    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_READ    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_WRITE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_PROTECT CTL_CODE(FILE_DEVICE_UNKNOWN, 0x804, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_ALLOC   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x805, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_FREE    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x806, METHOD_BUFFERED, FILE_ANY_ACCESS)

#pragma pack(push, 8)

typedef struct _MC_PING
{
    ULONG Magic;
    ULONG Version;
} MC_PING;

// Input and output for MC_IOCTL_BASE. Name is a module basename, matched as a
// case-insensitive suffix; an empty string selects the process image.
typedef struct _MC_MODULE
{
    ULONG   ProcessId;
    ULONG   Pad;
    WCHAR   Name[MC_MAX_MODULE];
    ULONG64 Base;
    ULONG64 Size;
} MC_MODULE;

// Header for READ/WRITE/PROTECT/ALLOC/FREE. WRITE carries its payload inline,
// immediately after this struct. Result returns the base for ALLOC, the old
// protection for PROTECT, and zero for FREE.
typedef struct _MC_MEM
{
    ULONG   ProcessId;
    ULONG   Pad;
    ULONG64 Address;
    ULONG64 Size;
    ULONG   Protect;
    ULONG   Reserved;
    ULONG64 Result;
} MC_MEM;

#pragma pack(pop)
