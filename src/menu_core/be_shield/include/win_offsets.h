// win_offsets.h — C11, Windows x64: build-pinned EPROCESS, MMVAD, PEB and LDR offsets for 25H2 26200.
#pragma once

// Source: Vergilius Project, _EPROCESS/_MMVAD_SHORT/_MMVAD_FLAGS/_PEB/_PEB_LDR_DATA/_LDR_DATA_TABLE_ENTRY,
// Windows 11 25H2 (build 26200), read 2026-12-04. All values are byte offsets from the structure base.

// 26H2 (26300) is an enablement release over the 24H2 kernel: ntoskrnl.exe
// reports 26100.9974 while RtlGetVersion reports 26300. The offsets belong to
// the kernel binary, so the identity is the binary build, and the live field
// check in McOffsetFailures() is what actually gates the driver.
#define MC_OS_BUILD 26100u

// MiLoadedModuleTree, kernel RVA on 26100.9974. The loader links each
// KLDR_DATA_TABLE_ENTRY into PsLoadedModuleList and inserts Node (+0xD0) here;
// MiLookupImageForAddress walks this tree to resolve a code address to an
// image. The root pointer is validated before use in loader.c.
#define MC_MI_LOADED_MODULE_TREE_RVA 0x00e2da00u

#define MC_EPROCESS_UNIQUE_PROCESS_ID 0x1d0u
#define MC_EPROCESS_ACTIVE_PROCESS_LINKS 0x1d8u
#define MC_EPROCESS_PEB 0x2e0u
#define MC_EPROCESS_THREAD_LIST_HEAD 0x370u
#define MC_EPROCESS_VAD_ROOT 0x558u
#define MC_EPROCESS_VAD_HINT 0x560u
#define MC_EPROCESS_VAD_COUNT 0x568u
#define MC_EPROCESS_IMAGE_FILE_NAME 0x338u

// _ETHREAD (Windows 11 25H2/26H2): ThreadListEntry 0x578, Cid 0x508
// (UniqueProcess 0x508, UniqueThread 0x510).
#define MC_ETHREAD_THREAD_LIST_ENTRY 0x578u
#define MC_ETHREAD_CID 0x508u

// _MMVAD_SHORT: VadNode 0x00, StartingVpn 0x18, EndingVpn 0x1c, flags union 0x30.
#define MC_MMVAD_STARTING_VPN 0x18u
#define MC_MMVAD_ENDING_VPN 0x1cu
#define MC_MMVAD_STARTING_VPN_HIGH 0x20u
#define MC_MMVAD_ENDING_VPN_HIGH 0x21u
#define MC_MMVAD_LONG_FLAGS 0x30u
#define MC_MMVAD_SHORT_SIZE 0x40u

// _MMVAD_FLAGS: VadType bit 4 (3 bits), Protection bit 7 (5 bits).
#define MC_VAD_TYPE_SHIFT 4u
#define MC_VAD_TYPE_MASK (7u << MC_VAD_TYPE_SHIFT)
#define MC_VAD_TYPE_PRIVATE 0u
#define MC_VAD_TYPE_IMAGE 2u
#define MC_VAD_PROTECTION_SHIFT 7u
#define MC_VAD_PROTECTION_MASK (0x1fu << MC_VAD_PROTECTION_SHIFT)
#define MC_VAD_PROTECTION_NO_ACCESS 0u

// _PEB: Ldr at 0x18. _PEB_LDR_DATA: list heads at 0x10, 0x20, 0x30.
#define MC_PEB_LDR 0x18u
#define MC_LDR_IN_LOAD_ORDER 0x10u
#define MC_LDR_IN_MEMORY_ORDER 0x20u
#define MC_LDR_IN_INIT_ORDER 0x30u

// _LDR_DATA_TABLE_ENTRY: links 0x00/0x10/0x20, DllBase 0x30, SizeOfImage 0x40, names 0x48/0x58.
#define MC_LDR_DLL_BASE 0x30u
#define MC_LDR_SIZE_OF_IMAGE 0x40u
#define MC_LDR_FULL_NAME 0x48u
#define MC_LDR_BASE_NAME 0x58u
#define MC_LDR_FLAGS 0x68u

#define MC_USER_MAX 0x7fffffff0000ull
#define MC_PAGE_MASK 0xfffull
