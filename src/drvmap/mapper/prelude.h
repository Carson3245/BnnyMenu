// prelude.h — forced include for the mapper target. The SDK's Windows.h no
// longer pulls winternl.h, which is where this SDK declares NTSTATUS; kdmapper's
// public header uses NTSTATUS without including it. winioctl.h supplies
// FILE_ANY_ACCESS for intel_driver.cpp.
#pragma once

#include <windows.h>
#include <winternl.h>
#include <winioctl.h>
