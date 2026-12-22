// dispatch.c — C11, Windows x64: IRP plumbing and IOCTL routing.
#include "drv.h"

NTSTATUS McDispatch(PDEVICE_OBJECT device, PIRP irp)
{
    UNREFERENCED_PARAMETER(device);

    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR information = 0;

    if (stack->MajorFunction != IRP_MJ_DEVICE_CONTROL)
    {
        status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        switch (stack->Parameters.DeviceIoControl.IoControlCode)
        {
        case MC_IOCTL_PING:
            status = McIoctlPing(irp, stack, &information);
            break;
        case MC_IOCTL_SELFTEST:
            status = McIoctlSelftest(irp, stack, &information);
            break;
        case MC_IOCTL_COPY:
            status = McIoctlCopy(irp, stack, &information);
            break;
        case MC_IOCTL_WALK:
            status = McIoctlWalk(irp, stack, &information);
            break;
        case MC_IOCTL_HIDE_RANGE:
            status = McIoctlHideRange(irp, stack, &information);
            break;
        case MC_IOCTL_UNHIDE_RANGE:
            status = McIoctlUnhideRange(irp, stack, &information);
            break;
        case MC_IOCTL_HIDE_MODULE:
            status = McIoctlHideModule(irp, stack, &information);
            break;
        case MC_IOCTL_HIDE_PROCESS:
            status = McIoctlHideProcess(irp, stack, &information);
            break;
        case MC_IOCTL_SHOW_PROCESS:
            status = McIoctlShowProcess(irp, stack, &information);
            break;
        case MC_IOCTL_PROTECT:
            status = McIoctlProtect(irp, stack, &information);
            break;
        case MC_IOCTL_CLOAK:
            status = McIoctlCloak(irp, stack, &information);
            break;
        case MC_IOCTL_ALLOC:
            status = McIoctlAlloc(irp, stack, &information);
            break;
        case MC_IOCTL_FREE:
            status = McIoctlFree(irp, stack, &information);
            break;
        case MC_IOCTL_MEMPROTECT:
            status = McIoctlMemProtect(irp, stack, &information);
            break;
        case MC_IOCTL_EXEC:
            status = McIoctlExec(irp, stack, &information);
            break;
        case MC_IOCTL_HIDE_DRIVER:
            status = McIoctlHideDriver(irp, stack, &information);
            break;
        case MC_IOCTL_THREAD:
            status = McIoctlThread(irp, stack, &information);
            break;
        case MC_IOCTL_KLIST:
            status = McIoctlKlist(irp, stack, &information);
            break;
        case MC_IOCTL_KREAD:
            status = McIoctlKread(irp, stack, &information);
            break;
        case MC_IOCTL_HIJACK:
            status = McIoctlHijack(irp, stack, &information);
            break;
        case MC_IOCTL_RESOLVE:
            status = McIoctlResolve(irp, stack, &information);
            break;
        case MC_IOCTL_PUBLISH:
            status = McIoctlPublish(irp, stack, &information);
            break;
        default:
            status = STATUS_INVALID_DEVICE_REQUEST;
            break;
        }
    }

    irp->IoStatus.Status = status;
    irp->IoStatus.Information = information;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS McCreateClose(PDEVICE_OBJECT device, PIRP irp)
{
    UNREFERENCED_PARAMETER(device);

    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
