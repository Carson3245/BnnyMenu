// main.cpp — map BenchMem.sys through kdmapper, then exercise every IOCTL verb.
#include <windows.h>
#include <filesystem>
#include <vector>
#include <cstring>
#include <string>

#include <kdmapper.hpp>
#include <utils.hpp>
#include <intel_driver.hpp>

#include "mc_abi.h"

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace
{
    bool IsElevated()
    {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return false;

        TOKEN_ELEVATION elevation{};
        DWORD size = sizeof(elevation);
        BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
        CloseHandle(token);
        return ok != FALSE && elevation.TokenIsElevated != 0;
    }

    std::vector<BYTE> ReadImage(const std::wstring& path)
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return {};

        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 64 * 1024 * 1024)
        {
            CloseHandle(file);
            return {};
        }

        std::vector<BYTE> image(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        BOOL ok = ReadFile(file, image.data(), static_cast<DWORD>(image.size()), &read, nullptr);
        CloseHandle(file);

        if (ok == FALSE || read != image.size())
            return {};

        return image;
    }

    bool Send(HANDLE device, DWORD code, void* in, DWORD inSize, void* out, DWORD outSize, DWORD* returned)
    {
        DWORD bytes = 0;
        BOOL ok = DeviceIoControl(device, code, in, inSize, out, outSize, &bytes, nullptr);
        if (returned != nullptr)
            *returned = bytes;
        return ok != FALSE;
    }

    bool SelfTest(HANDLE device)
    {
        const ULONG pid = GetCurrentProcessId();
        DWORD bytes = 0;

        MC_PING ping{};
        if (!Send(device, MC_IOCTL_PING, nullptr, 0, &ping, sizeof(ping), &bytes))
        {
            kdmLog(L"[-] selftest PING: error " << GetLastError() << std::endl);
            return false;
        }
        if (ping.Magic != MC_MAGIC || ping.Version != MC_VERSION)
        {
            kdmLog(L"[-] selftest PING: bad reply" << std::endl);
            return false;
        }

        MC_MODULE module{};
        module.ProcessId = pid;
        if (!Send(device, MC_IOCTL_BASE, &module, sizeof(module), &module, sizeof(module), &bytes) ||
            module.Base == 0)
        {
            kdmLog(L"[-] selftest BASE: error " << GetLastError() << std::endl);
            return false;
        }
        kdmLog(L"[+] BASE image 0x" << std::hex << module.Base
               << L" size 0x" << module.Size << std::dec << std::endl);

        BYTE mz[2] = {};
        MC_MEM header{};
        header.ProcessId = pid;
        header.Address = module.Base;
        header.Size = sizeof(mz);
        if (!Send(device, MC_IOCTL_READ, &header, sizeof(header), mz, sizeof(mz), &bytes) ||
            mz[0] != 'M' || mz[1] != 'Z')
        {
            kdmLog(L"[-] selftest READ: header mismatch, error " << GetLastError() << std::endl);
            return false;
        }
        kdmLog(L"[+] READ header ok" << std::endl);

        MC_MEM alloc{};
        alloc.ProcessId = pid;
        alloc.Size = 0x1000;
        alloc.Protect = PAGE_READWRITE;
        if (!Send(device, MC_IOCTL_ALLOC, &alloc, sizeof(alloc), &alloc, sizeof(alloc), &bytes) ||
            alloc.Result == 0)
        {
            kdmLog(L"[-] selftest ALLOC: error " << GetLastError() << std::endl);
            return false;
        }
        const ULONG64 page = alloc.Result;
        kdmLog(L"[+] ALLOC 0x" << std::hex << page << std::dec << std::endl);

        const BYTE pattern[16] = { 'B', 'e', 'n', 'c', 'h', 'M', 'e', 'm', 0, 1, 2, 3, 4, 5, 6, 7 };
        std::vector<BYTE> packet(sizeof(MC_MEM) + sizeof(pattern));
        MC_MEM write{};
        write.ProcessId = pid;
        write.Address = page;
        write.Size = sizeof(pattern);
        std::memcpy(packet.data(), &write, sizeof(write));
        std::memcpy(packet.data() + sizeof(write), pattern, sizeof(pattern));

        if (!Send(device, MC_IOCTL_WRITE, packet.data(), static_cast<DWORD>(packet.size()), nullptr, 0, &bytes))
        {
            kdmLog(L"[-] selftest WRITE: error " << GetLastError() << std::endl);
            return false;
        }

        MC_MEM protect{};
        protect.ProcessId = pid;
        protect.Address = page;
        protect.Size = sizeof(pattern);
        protect.Protect = PAGE_READONLY;
        if (!Send(device, MC_IOCTL_PROTECT, &protect, sizeof(protect), &protect, sizeof(protect), &bytes))
        {
            kdmLog(L"[-] selftest PROTECT: error " << GetLastError() << std::endl);
            return false;
        }

        BYTE echo[sizeof(pattern)] = {};
        header.ProcessId = pid;
        header.Address = page;
        header.Size = sizeof(pattern);
        if (!Send(device, MC_IOCTL_READ, &header, sizeof(header), echo, sizeof(echo), &bytes) ||
            std::memcmp(echo, pattern, sizeof(pattern)) != 0)
        {
            kdmLog(L"[-] selftest READ back: mismatch, error " << GetLastError() << std::endl);
            return false;
        }

        MC_MEM release{};
        release.ProcessId = pid;
        release.Address = page;
        if (!Send(device, MC_IOCTL_FREE, &release, sizeof(release), &release, sizeof(release), &bytes))
        {
            kdmLog(L"[-] selftest FREE: error " << GetLastError() << std::endl);
            return false;
        }

        kdmLog(L"[+] WRITE/PROTECT/READ/FREE ok" << std::endl);
        return true;
    }

    LONG WINAPI CrashHandler(EXCEPTION_POINTERS*)
    {
        if (intel_driver::hDevice != nullptr && intel_driver::hDevice != INVALID_HANDLE_VALUE)
            intel_driver::Unload();
        return EXCEPTION_EXECUTE_HANDLER;
    }

    void Usage()
    {
        kdmLog(L"usage: bench_mapper.exe <driver.sys> [--pool|--indpages] [--no-test]\n"
               L"  --pool      ExAllocatePool image allocation (default, proven path)\n"
               L"  --indpages  MmAllocateIndependentPages image allocation\n"
               L"  --no-test   map only; skip the BenchMem device selftest\n");
    }
}

int wmain(int argc, wchar_t** argv)
{
    SetUnhandledExceptionFilter(CrashHandler);

    std::wstring imagePath;
    bool independentPages = false;
    bool skipTest = false;

    for (int i = 1; i < argc; i++)
    {
        std::wstring arg = argv[i];

        if (arg == L"--indpages")
        {
            independentPages = true;
            continue;
        }
        if (arg == L"--pool")
        {
            independentPages = false;
            continue;
        }
        if (arg == L"--no-test")
        {
            skipTest = true;
            continue;
        }
        if (arg == L"--help" || arg == L"-h")
        {
            Usage();
            return 0;
        }
        if (imagePath.empty())
        {
            imagePath = arg;
            continue;
        }

        Usage();
        return 1;
    }

    if (imagePath.empty())
    {
        wchar_t modulePath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, modulePath, MAX_PATH) != 0)
            imagePath = (std::filesystem::path(modulePath).parent_path() / L"BenchMem.sys").wstring();
        else
            imagePath = L"BenchMem.sys";
    }

    if (!IsElevated())
    {
        kdmLog(L"[-] administrator token required" << std::endl);
        return 2;
    }

    std::vector<BYTE> image = ReadImage(imagePath);
    if (image.empty())
    {
        kdmLog(L"[-] cannot read " << imagePath << std::endl);
        return 3;
    }

    kdmLog(L"[+] image " << imagePath << L" (" << image.size() << L" bytes)" << std::endl);

    if (!NT_SUCCESS(intel_driver::Load()) || intel_driver::hDevice == INVALID_HANDLE_VALUE)
    {
        kdmLog(L"[-] provider load failed, error " << GetLastError() << std::endl);
        return 4;
    }

    NTSTATUS entryStatus = (NTSTATUS)0xC0000001;
    kdmapper::AllocationMode mode = independentPages
        ? kdmapper::AllocationMode::AllocateIndependentPages
        : kdmapper::AllocationMode::AllocatePool;

    const ULONG64 mappedBase = kdmapper::MapDriver(image.data(), 0, 0, false, true, mode, false, nullptr, &entryStatus);
    intel_driver::Unload();

    if (mappedBase == 0)
    {
        kdmLog(L"[-] mapping failed" << std::endl);
        return 5;
    }

    kdmLog(L"[+] mapped at 0x" << std::hex << mappedBase
           << L", DriverEntry 0x" << static_cast<ULONG>(entryStatus) << std::dec << std::endl);

    if (!NT_SUCCESS(entryStatus))
        kdmLog(L"[!] DriverEntry did not return success" << std::endl);

    if (skipTest)
        return NT_SUCCESS(entryStatus) ? 0 : 5;

    HANDLE device = CreateFileW(MC_DEVICE_WIN32, GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (device == INVALID_HANDLE_VALUE)
    {
        kdmLog(L"[-] device open failed, error " << GetLastError() << std::endl);
        return 6;
    }

    const bool ok = SelfTest(device);
    CloseHandle(device);

    return ok ? 0 : 7;
}
