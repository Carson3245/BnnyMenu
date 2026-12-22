// driver.c - C11, Windows x64: DriverEntry, named device, process notify and unload.
#include "drv.h"
#include <wdmsec.h>

// Not declared by the WDK headers used for this build, but exported by ntoskrnl.
NTKERNELAPI NTSTATUS NTAPI IoCreateDriver(
    _In_opt_ PUNICODE_STRING DriverName,
    _In_ PDRIVER_INITIALIZE InitializationFunction);

MC_STATE g_Mc;

// Allocation range handed to the entry point by a mapper. Zero on an I/O
// manager load. Copied into g_Mc once the driver object exists.
static PVOID g_MappedBase;
static ULONG g_MappedSize;

// Linker anchor for this image. With destroyHeader mappers the header page is
// not written; the anchor still lands at the virtual base and gives the loader
// lookup an arithmetic range when no explicit range was passed.
extern UCHAR __ImageBase;

#define MC_FALLBACK_IMAGE_SIZE 0x20000u

// ---------------------------------------------------------------- status log --
// The device is the last thing built, so a failure before it leaves the client
// with no channel. The registry is reachable from the moment the image runs:
// every stage writes its NTSTATUS to HKLM\SOFTWARE\BnnyShield, and the elevated
// client reads it after a failed map.
VOID McWriteStatus(PCWSTR name, ULONG value)
{
    UNICODE_STRING path;
    UNICODE_STRING value_name;
    RtlInitUnicodeString(&path, L"\\Registry\\Machine\\SOFTWARE\\BnnyShield");
    RtlInitUnicodeString(&value_name, name);

    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL, NULL);

    HANDLE key = NULL;
    if (!NT_SUCCESS(ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL,
                                REG_OPTION_NON_VOLATILE, NULL)))
        return;

    ZwSetValueKey(key, &value_name, 0, REG_DWORD, &value, sizeof(value));
    ZwClose(key);
}

// ------------------------------------------------------------------- device --
static NTSTATUS McCreateDevice(PDRIVER_OBJECT driver)
{
    UNICODE_STRING device_name;
    UNICODE_STRING symlink_name;
    RtlInitUnicodeString(&device_name, MC_DEVICE_NAME);
    RtlInitUnicodeString(&symlink_name, MC_SYMLINK_NAME);

    // The menu runs at the game's integrity level, not as SYSTEM. First-caller
    // authorization still owns the device; the DACL only makes it reachable.
    DECLARE_CONST_UNICODE_STRING(sddl, L"D:P(A;;GA;;;BU)");

    NTSTATUS status = IoCreateDeviceSecure(driver, 0, &device_name, FILE_DEVICE_UNKNOWN,
                                           FILE_DEVICE_SECURE_OPEN, FALSE, &sddl, NULL,
                                           &g_Mc.DeviceObject);
    if (NT_SUCCESS(status))
    {
        g_Mc.SecureDevice = TRUE;
    }
    else
    {
        McWriteStatus(L"Secure", (ULONG)status);

        // Newer kernels can refuse the secure variant for an image that no
        // loaded driver object backs. A plain device is enough to run; the
        // elevated client widens the DACL after it opens the handle.
        g_Mc.SecureDevice = FALSE;
        status = IoCreateDevice(driver, 0, &device_name, FILE_DEVICE_UNKNOWN,
                                FILE_DEVICE_SECURE_OPEN, FALSE, &g_Mc.DeviceObject);
        if (!NT_SUCCESS(status))
        {
            McWriteStatus(L"Plain", (ULONG)status);
            return status;
        }

        McWriteStatus(L"Plain", 0);
    }

    g_Mc.DeviceObject->Flags |= DO_BUFFERED_IO;
    g_Mc.DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

    // A previous manual map can leave a dangling symlink behind when its
    // anonymous driver object is freed; clear it before creating ours.
    IoDeleteSymbolicLink(&symlink_name);

    status = IoCreateSymbolicLink(&symlink_name, &device_name);
    if (!NT_SUCCESS(status))
    {
        IoDeleteDevice(g_Mc.DeviceObject);
        g_Mc.DeviceObject = NULL;
        McWriteStatus(L"Link", (ULONG)status);
        return status;
    }

    g_Mc.SymlinkCreated = TRUE;
    return STATUS_SUCCESS;
}

// Rebuild the names a previous cloak deleted. The device object itself was
// removed by McHideDevice, so McCreateDevice runs again against the same
// driver object. An existing object with a missing symlink is repaired in
// place; only the fully hidden state allocates a new device.
NTSTATUS McPublishDevice(VOID)
{
    PDRIVER_OBJECT driver = g_Mc.DriverObject;
    if (driver == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    if (g_Mc.DeviceObject != NULL && g_Mc.SymlinkCreated)
        return STATUS_SUCCESS;

    if (g_Mc.DeviceObject != NULL)
    {
        UNICODE_STRING device_name;
        UNICODE_STRING symlink_name;
        RtlInitUnicodeString(&device_name, MC_DEVICE_NAME);
        RtlInitUnicodeString(&symlink_name, MC_SYMLINK_NAME);

        IoDeleteSymbolicLink(&symlink_name);
        NTSTATUS status = IoCreateSymbolicLink(&symlink_name, &device_name);
        if (NT_SUCCESS(status))
            g_Mc.SymlinkCreated = TRUE;
        return status;
    }

    return McCreateDevice(driver);
}

static NTSTATUS McDriverInitialize(PDRIVER_OBJECT driver, PUNICODE_STRING registry_path);

// The entry runs inside a user thread's syscall context on this mapper. When
// the object manager refuses the driver object there, a system thread gives it
// a plain PASSIVE context with no user-mode caller behind it. The named create
// is tried first; if the name itself is what the kernel rejects, an anonymous
// object is created and kept alive by the reference taken in the initializer.
static VOID McRetryThread(PVOID context)
{
    UNREFERENCED_PARAMETER(context);

    UNICODE_STRING name;
    RtlInitUnicodeString(&name, MC_DRIVER_NAME);
    LARGE_INTEGER delay;

    for (ULONG attempt = 0; attempt < 40; attempt++)
    {
        McWriteStatus(L"Attempts", attempt + 1);

        const BOOLEAN anonymous = attempt >= 20;
        NTSTATUS status = IoCreateDriver(anonymous ? NULL : &name, &McDriverInitialize);
        McWriteStatus(anonymous ? L"Anon" : L"Retry", (ULONG)status);
        if (NT_SUCCESS(status))
            break;

        delay.QuadPart = -5000000LL; // 500 ms
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static BOOLEAN McStartRetry(VOID)
{
    HANDLE thread = NULL;
    if (!NT_SUCCESS(PsCreateSystemThread(&thread, THREAD_ALL_ACCESS, NULL, NULL, NULL,
                                         McRetryThread, NULL)))
        return FALSE;

    ZwClose(thread);
    return TRUE;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry_path)
{
    McWriteStatus(L"Load", 1);

    // The mapper passes (image base, written image size) in the two entry
    // arguments. A registry path is a kernel pointer; an image size is small.
    // Keep the range for the loader entry that McProtect publishes.
    if (driver != NULL && (ULONG_PTR)registry_path < 0x100000)
    {
        g_MappedBase = (PVOID)driver;
        g_MappedSize = (ULONG)(ULONG_PTR)registry_path;
        McWriteStatus(L"MapSize", g_MappedSize);
        driver = NULL;
        registry_path = NULL;
    }

    // Manual mappers invoke the entry point with no I/O manager driver object.
    if (driver != NULL)
        return McDriverInitialize(driver, registry_path);

    // The namespace reference keeps the driver object alive after the
    // mapper's entry call returns. An anonymous object is reaped by the
    // object manager and takes its device with it.
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, MC_DRIVER_NAME);
    NTSTATUS status = IoCreateDriver(&name, &McDriverInitialize);
    McWriteStatus(L"Entry", (ULONG)status);

    if (NT_SUCCESS(status))
        return status;

    // Keep the image and retry out of a system thread. The client polls for the
    // device for ten seconds, which covers most of this window.
    McWriteStatus(L"Retrying", McStartRetry() ? 1u : 0u);
    return STATUS_SUCCESS;
}

static NTSTATUS McDriverInitialize(PDRIVER_OBJECT driver, PUNICODE_STRING registry_path)
{
    UNREFERENCED_PARAMETER(registry_path);

    RtlZeroMemory(&g_Mc, sizeof(g_Mc));
    g_Mc.DriverObject = driver;
    g_Mc.SelfBase = g_MappedBase;
    g_Mc.SelfSize = g_MappedSize;

    if (g_Mc.SelfBase == NULL)
    {
        g_Mc.SelfBase = (PVOID)&__ImageBase;
        g_Mc.SelfSize = MC_FALLBACK_IMAGE_SIZE;
    }
    ExInitializeFastMutex(&g_Mc.Lock);
    InitializeListHead(&g_Mc.HiddenRanges);
    InitializeListHead(&g_Mc.HiddenProcesses);

    // An anonymous driver object is dropped as soon as IoCreateDriver returns.
    // The reference keeps it, and its device, alive for the session.
    ObReferenceObjectByPointer(driver, 0, NULL, KernelMode);

    driver->MajorFunction[IRP_MJ_CREATE] = McCreateClose;
    driver->MajorFunction[IRP_MJ_CLOSE] = McCreateClose;
    driver->MajorFunction[IRP_MJ_CLEANUP] = McCreateClose;
    driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = McDispatch;
    driver->DriverUnload = McUnload;

    NTSTATUS status = McCreateDevice(driver);
    McWriteStatus(L"Device", (ULONG)status);
    if (!NT_SUCCESS(status))
        return status;

    // Bind the process-notify callback only to a driver object the I/O manager
    // owns. On a manual-mapped image DriverSection is NULL: the callback record
    // would then point into a pool image the kernel has no loaded-module entry
    // for, and every later process create/exit would enter code the memory
    // manager cannot page back in. The device IRPs cover the range teardown, so
    // the callback is optional there.
    if (driver->DriverSection != NULL)
    {
        status = PsSetCreateProcessNotifyRoutineEx(McProcessNotify, FALSE);
        if (NT_SUCCESS(status))
            g_Mc.NotifyRegistered = TRUE;
        else
            status = STATUS_SUCCESS;
        McWriteStatus(L"Notify", (ULONG)status);
    }

    McWriteStatus(L"Ready", 1);
    return status;
}

VOID McUnload(PDRIVER_OBJECT driver)
{
    UNREFERENCED_PARAMETER(driver);

    McWriteStatus(L"Unload", 1);

    if (g_Mc.NotifyRegistered)
    {
        PsSetCreateProcessNotifyRoutineEx(McProcessNotify, TRUE);
        g_Mc.NotifyRegistered = FALSE;
    }
    McUnprotect();
    McLoaderUnregister();
    McUnhideAll();
    McShowAllProcesses();
    McHideDevice();
}

VOID McProcessNotify(PEPROCESS process, HANDLE pid, PPS_CREATE_NOTIFY_INFO info)
{
    UNREFERENCED_PARAMETER(pid);

    if (info == NULL)
    {
        McDropRanges(process);
        McForgetProcess(process);
    }
}
