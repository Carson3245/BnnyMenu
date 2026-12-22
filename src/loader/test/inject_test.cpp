#include "../src/injector.hpp"

#include <cstdio>
#include <cstdlib>

int wmain(int argc, wchar_t** argv)
{
	if (argc < 3)
	{
		std::wprintf(L"usage: inject_test <pid> <dll>\n");
		return 2;
	}

	const DWORD pid = static_cast<DWORD>(std::wcstoul(argv[1], nullptr, 10));
	std::wstring error;
	const bool ok = bnny::InjectDll(pid, argv[2], error);
	std::wprintf(L"%s%s%s\n", ok ? L"OK" : L"FAIL", error.empty() ? L"" : L": ", error.c_str());
	return ok ? 0 : 1;
}
