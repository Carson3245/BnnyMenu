// driver.c — device lifecycle for a manually mapped WDM driver. C11, x64.
#include "drv.h"
#include <wdmsec.h>

// Exported by ntoskrnl but absent from the trimmed WDK headers used here.
NTKERNELAPI NTSTATUS NTAPI IoCreateDriver(
    _In_opt_ PUNICODE_STRING DriverName,
    _In_ PDRIVER_INITIALIZE InitializationFunction);

static PDEVICE_OBJECT g_Device = NULL;

static NTSTATUS McCreateDevice(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING deviceName;
    UNICODE_STRING linkName;

    RtlInitUnicodeString(&deviceName, MC_DEVICE_NAME);
    RtlInitUnicodeString(&linkName, MC_SYMLINK_NAME);

    // The menu runs at the game's integrity level, not SYSTEM.
    DECLARE_CONST_UNICODE_STRING(sddl, L"D:P(A;;GA;;;BU)");

    NTSTATUS status = IoCreateDeviceSecure(DriverObject, 0, &deviceName, FILE_DEVICE_UNKNOWN,
                                           FILE_DEVICE_SECURE_OPEN, FALSE, &sddl, NULL,
                                           &g_Device);
    if (!NT_SUCCESS(status))
        return status;

    g_Device->Flags |= DO_BUFFERED_IO;
    g_Device->Flags &= ~DO_DEVICE_INITIALIZING;

    // A previous map can leave the symlink behind; the name is ours to take.
    IoDeleteSymbolicLink(&linkName);

    status = IoCreateSymbolicLink(&linkName, &deviceName);
    if (!NT_SUCCESS(status))
    {
        IoDeleteDevice(g_Device);
        g_Device = NULL;
        return status;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS McDriverInitialize(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->MajorFunction[IRP_MJ_CREATE] = McCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = McCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = McCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = McDeviceControl;
    DriverObject->DriverUnload = McUnload;

    return McCreateDevice(DriverObject);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    // kdmapper invokes the entry point with no I/O manager driver object.
    if (DriverObject != NULL)
        return McDriverInitialize(DriverObject, RegistryPath);

    // The name keeps the object alive after the mapper's entry call returns.
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, MC_DRIVER_NAME);
    return IoCreateDriver(&name, &McDriverInitialize);
}

VOID McUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    UNICODE_STRING linkName;
    RtlInitUnicodeString(&linkName, MC_SYMLINK_NAME);
    IoDeleteSymbolicLink(&linkName);

    if (g_Device != NULL)
    {
        IoDeleteDevice(g_Device);
        g_Device = NULL;
    }
}
