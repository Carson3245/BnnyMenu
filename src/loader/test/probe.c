#include <windows.h>
#include <wchar.h>

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
	(void)module;
	(void)reserved;

	if (reason == DLL_PROCESS_ATTACH)
	{
		wchar_t path[MAX_PATH] = {0};
		const DWORD length = GetTempPathW(MAX_PATH, path);
		if (length > 0 && length < MAX_PATH)
		{
			wcscat_s(path, MAX_PATH, L"bnny_probe.txt");
			HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
			    FILE_ATTRIBUTE_NORMAL, NULL);
			if (file != INVALID_HANDLE_VALUE)
			{
				DWORD written = 0;
				WriteFile(file, "mapped", 6, &written, NULL);
				CloseHandle(file);
			}
		}
	}

	return TRUE;
}


