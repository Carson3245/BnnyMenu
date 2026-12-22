// shared.h — C11, Windows x64: IOCTL ABI shared by the be_shield driver and its client.
#pragma once
#include <stdint.h>

#ifndef CTL_CODE
#define CTL_CODE(DeviceType, Function, Method, Access) \
    (((DeviceType) << 16) | ((Access) << 14) | ((Function) << 2) | (Method))
#endif
#ifndef FILE_DEVICE_UNKNOWN
#define FILE_DEVICE_UNKNOWN 0x00000022
#endif
#ifndef METHOD_BUFFERED
#define METHOD_BUFFERED 0
#endif
#ifndef FILE_ANY_ACCESS
#define FILE_ANY_ACCESS 0
#endif

#define MC_DEVICE_NAME L"\\Device\\BnnyShieldC5F2"
#define MC_SYMLINK_NAME L"\\??\\BnnyShieldC5F2"
#define MC_CLIENT_PATH L"\\\\?\\GLOBALROOT\\Device\\BnnyShieldC5F2"
#define MC_DRIVER_NAME L"\\Driver\\BnnyShieldC5F2"

#define MC_MAGIC 0x4d435348u
#define MC_VERSION 12u
// Oldest client this driver still answers. Additive IOCTLs do not raise this:
// a resident driver keeps serving an older injector until the .sys itself changes.
#define MC_VERSION_MIN 4u
#define MC_IOCTL_BASE 0x8a0u
#define MC_MAX_COPY (1024ull * 1024ull)
#define MC_MAX_KREAD (8ull * 1024ull * 1024ull)
#define MC_MAX_KMODULES 256u
#define MC_MAX_TIDS 256u

#define MC_IOCTL_PING CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_COPY CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 1, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_WALK CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_HIDE_RANGE CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 3, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_UNHIDE_RANGE CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 4, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_HIDE_MODULE CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 5, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_HIDE_PROCESS CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 6, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_SHOW_PROCESS CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 7, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_PROTECT CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 8, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_CLOAK CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 9, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_ALLOC CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 10, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_FREE CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 11, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_MEMPROTECT CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 12, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_EXEC CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 13, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_HIDE_DRIVER CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 14, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_SELFTEST CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 15, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_THREAD CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 16, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_KLIST CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 17, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_KREAD CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 18, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_HIJACK CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 19, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MC_IOCTL_RESOLVE CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 20, METHOD_BUFFERED, FILE_ANY_ACCESS)
// A held handle asks the driver to rebuild the device object and its symlink.
// Cloak deletes both names after the first consumer attaches; without this the
// next game process (Steam starts it, so no handle is inherited) cannot open
// the shield and runs unprotected.
#define MC_IOCTL_PUBLISH CTL_CODE(FILE_DEVICE_UNKNOWN, MC_IOCTL_BASE + 21, METHOD_BUFFERED, FILE_ANY_ACCESS)

#pragma pack(push, 8)
typedef struct _MC_REQUEST
{
    uint32_t pid;
    uint32_t write;
    uint64_t address;
    uint64_t size;
} MC_REQUEST;

typedef struct _MC_RANGE
{
    uint32_t pid;
    uint32_t flags;
    uint64_t base;
    uint64_t size;
} MC_RANGE;

typedef struct _MC_PID
{
    uint32_t pid;
    uint32_t client_pid;
} MC_PID;

typedef struct _MC_MODULE
{
    uint64_t base;
    uint64_t size;
    uint16_t name[64];
} MC_MODULE;

typedef struct _MC_MODULE_LIST
{
    uint32_t count;
    uint32_t capacity;
    MC_MODULE modules[1];
} MC_MODULE_LIST;

typedef struct _MC_PING
{
    uint32_t magic;
    uint32_t version;
    uint32_t build;
    uint32_t flags;
} MC_PING;

// Compares the build-pinned offset table against exported kernel accessors on
// the running kernel. failed is a bitmask: 1 unique id, 2 PEB, 4 image name.
typedef struct _MC_SELFTEST
{
    uint32_t magic;
    uint32_t checks;
    uint32_t failed;
    uint32_t detail;
} MC_SELFTEST;

typedef struct _MC_ALLOC
{
    uint32_t pid;
    uint32_t protect;
    uint64_t size;
    uint64_t address;
} MC_ALLOC;

typedef struct _MC_EXEC
{
    uint32_t pid;
    uint32_t thread_count;
    uint64_t stub;
    uint64_t stack;
    uint64_t data;
    uint64_t flag;
    uint64_t stage_address;
    uint32_t timeout_ms;
    uint32_t thread_index;
    uint32_t stage;
    uint32_t completed;
    uint32_t last_status;
    uint32_t enum_status;
    // Per-step attempt counts for the hijack route: index = the step code the
    // driver wrote, [10] = attempts made, [11] = status the thread
    // enumeration ended with. One run then says which call refused and for how
    // many threads, instead of one number for the first thread only.
    uint32_t steps[12];
    uint32_t tids[MC_MAX_TIDS];
} MC_EXEC;

// Kernel module table. base/size come from SystemModuleInformation, which the
// driver queries through ZwQuerySystemInformation. name is the file name only.
typedef struct _MC_KMODULE
{
    uint64_t base;
    uint64_t size;
    uint32_t flags;
    uint32_t reserved;
    char name[256];
} MC_KMODULE;

typedef struct _MC_KMODULE_LIST
{
    uint32_t count;     // modules written
    uint32_t capacity;  // slots available in this buffer
    uint32_t total;     // modules in the system
    uint32_t reserved;
    MC_KMODULE modules[1];
} MC_KMODULE_LIST;

// Request: address + size in, data follows the header on return. The caller
// allocates sizeof(MC_KREAD) + size and passes the same buffer as in and out;
// written and status are filled by the driver.
typedef struct _MC_KREAD
{
    uint64_t address;
    uint64_t size;
    uint32_t written;
    int32_t status;
    uint32_t reserved[2];
} MC_KREAD;
#pragma pack(pop)
