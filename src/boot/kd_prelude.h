// kd_prelude.h — forced include for the boot target. This SDK declares NTSTATUS
// in winternl.h, which Windows.h does not pull; kdmapper's public header uses
// NTSTATUS before including anything that defines it. winioctl.h supplies
// FILE_ANY_ACCESS for intel_driver.cpp.
#pragma once

#include <windows.h>
#include <winternl.h>
#include <winioctl.h>
