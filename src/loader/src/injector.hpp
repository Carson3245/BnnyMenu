#pragma once

#include <windows.h>
#include <string>

namespace bnny
{
	// Manual-map |dllPath| into |pid|, register its unwind table, and call its
	// PE entry point on a hijacked existing thread. Tries the kernel shield path
	// first when |preferKernel| is set and the device is present. Returns false
	// with a human-readable error on failure.
	bool InjectDll(DWORD pid, const std::wstring& dllPath, std::wstring& error,
	    bool preferKernel = false, HANDLE device = INVALID_HANDLE_VALUE);

	// True when the target process is x64 and not WOW64.
	bool IsTargetX64(HANDLE process);

	std::wstring FormatWin32Error(DWORD error);
}
