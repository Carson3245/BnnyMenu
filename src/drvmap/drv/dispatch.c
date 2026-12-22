// dispatch.c — IRP entry points and one handler per IOCTL. C11, x64.
#include "drv.h"

NTSTATUS McCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS McDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    PVOID buffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG inLength = stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLength = stack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG code = stack->Parameters.DeviceIoControl.IoControlCode;

    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR information = 0;

    switch (code)
    {
    case MC_IOCTL_PING:
        if (buffer != NULL && outLength >= sizeof(MC_PING))
        {
            MC_PING* ping = (MC_PING*)buffer;
            ping->Magic = MC_MAGIC;
            ping->Version = MC_VERSION;
            information = sizeof(MC_PING);
            status = STATUS_SUCCESS;
        }
        else
        {
            status = STATUS_BUFFER_TOO_SMALL;
        }
        break;

    case MC_IOCTL_BASE:
    {
        if (buffer == NULL || inLength < sizeof(MC_MODULE) || outLength < sizeof(MC_MODULE))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        MC_MODULE request;
        RtlCopyMemory(&request, buffer, sizeof(request));
        request.Name[MC_MAX_MODULE - 1] = L'\0';

        if (request.ProcessId == 0)
        {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        PEPROCESS process = NULL;
        status = McLookupProcess(request.ProcessId, &process);
        if (!NT_SUCCESS(status))
            break;

        status = McModuleInfo(process, request.Name, &request.Base, &request.Size);
        McReleaseProcess(process);

        if (NT_SUCCESS(status))
        {
            RtlCopyMemory(buffer, &request, sizeof(request));
            information = sizeof(request);
        }
        break;
    }

    case MC_IOCTL_READ:
    {
        if (buffer == NULL || inLength < sizeof(MC_MEM))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        MC_MEM request;
        RtlCopyMemory(&request, buffer, sizeof(request));

        if (request.ProcessId == 0 || request.Address == 0 || request.Size == 0 ||
            request.Size > MC_MAX_TRANSFER)
        {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        if ((ULONG64)outLength < request.Size)
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        PEPROCESS process = NULL;
        status = McLookupProcess(request.ProcessId, &process);
        if (!NT_SUCCESS(status))
            break;

        SIZE_T copied = 0;
        status = McReadMemory(process, request.Address, buffer, (SIZE_T)request.Size, &copied);
        McReleaseProcess(process);

        if (NT_SUCCESS(status))
            information = copied;
        break;
    }

    case MC_IOCTL_WRITE:
    {
        if (buffer == NULL || inLength < sizeof(MC_MEM))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        MC_MEM request;
        RtlCopyMemory(&request, buffer, sizeof(request));

        if (request.ProcessId == 0 || request.Address == 0 || request.Size == 0 ||
            request.Size > MC_MAX_TRANSFER)
        {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        if ((ULONG64)inLength < (ULONG64)sizeof(MC_MEM) + request.Size)
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        PEPROCESS process = NULL;
        status = McLookupProcess(request.ProcessId, &process);
        if (!NT_SUCCESS(status))
            break;

        SIZE_T copied = 0;
        status = McWriteMemory(process, request.Address, (PUCHAR)buffer + sizeof(MC_MEM),
                               (SIZE_T)request.Size, &copied);
        McReleaseProcess(process);

        if (NT_SUCCESS(status))
            information = copied;
        break;
    }

    case MC_IOCTL_PROTECT:
    {
        if (buffer == NULL || inLength < sizeof(MC_MEM) || outLength < sizeof(MC_MEM))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        MC_MEM request;
        RtlCopyMemory(&request, buffer, sizeof(request));

        if (request.ProcessId == 0)
        {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        PEPROCESS process = NULL;
        status = McLookupProcess(request.ProcessId, &process);
        if (!NT_SUCCESS(status))
            break;

        ULONG oldProtect = 0;
        status = McProtectMemory(process, request.Address, (SIZE_T)request.Size,
                                 request.Protect, &oldProtect);
        McReleaseProcess(process);

        if (NT_SUCCESS(status))
        {
            request.Result = oldProtect;
            RtlCopyMemory(buffer, &request, sizeof(request));
            information = sizeof(request);
        }
        break;
    }

    case MC_IOCTL_ALLOC:
    {
        if (buffer == NULL || inLength < sizeof(MC_MEM) || outLength < sizeof(MC_MEM))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        MC_MEM request;
        RtlCopyMemory(&request, buffer, sizeof(request));

        if (request.ProcessId == 0)
        {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        PEPROCESS process = NULL;
        status = McLookupProcess(request.ProcessId, &process);
        if (!NT_SUCCESS(status))
            break;

        ULONG64 base = 0;
        status = McAllocMemory(process, &base, (SIZE_T)request.Size, request.Protect);
        McReleaseProcess(process);

        if (NT_SUCCESS(status))
        {
            request.Result = base;
            RtlCopyMemory(buffer, &request, sizeof(request));
            information = sizeof(request);
        }
        break;
    }

    case MC_IOCTL_FREE:
    {
        if (buffer == NULL || inLength < sizeof(MC_MEM) || outLength < sizeof(MC_MEM))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }

        MC_MEM request;
        RtlCopyMemory(&request, buffer, sizeof(request));

        if (request.ProcessId == 0)
        {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        PEPROCESS process = NULL;
        status = McLookupProcess(request.ProcessId, &process);
        if (!NT_SUCCESS(status))
            break;

        status = McFreeMemory(process, request.Address);
        McReleaseProcess(process);

        if (NT_SUCCESS(status))
        {
            request.Result = 0;
            RtlCopyMemory(buffer, &request, sizeof(request));
            information = sizeof(request);
        }
        break;
    }

    default:
        break;
    }

    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}
