// refs.c — C11, Windows x64: process lookup and the matching dereference.
#include "drv.h"

NTSTATUS McLookupProcess(ULONG pid, PEPROCESS* process)
{
    if (!process || pid == 0)
        return STATUS_INVALID_PARAMETER;

    *process = NULL;
    return PsLookupProcessByProcessId(ULongToHandle(pid), process);
}

VOID McReleaseProcess(PEPROCESS process)
{
    if (process)
        ObDereferenceObject(process);
}

BOOLEAN McProcessActive(PEPROCESS process)
{
    return process && PsGetProcessExitStatus(process) == STATUS_PENDING;
}
