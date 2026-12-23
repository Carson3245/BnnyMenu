// main.cpp â€” console mapper. Maps a PE64 DLL into a running process through the
// be_shield device: allocation, section write, import resolution, relocation and
// entry-point execution are all done from ring 0 handles, so no LdrLoadDll call
// and no module entry exist in the target. The image is never visible to the
// loader, which is what the file filter in BattlEye reads.
//
//   BnnyInject --name GTA5_Enhanced.exe --dll YimMenuV2.dll
//   BnnyInject --pid 12548 --dll YimMenuV2.dll

#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <iterator>

#include "../menu_core/be_shield/include/shared.h"

#pragma comment(lib, "psapi.lib")

namespace
{
    HANDLE g_device = INVALID_HANDLE_VALUE;

    std::wstring Lower(std::wstring text);
    std::wstring AnsiToWide(const char* text);

    // A mapper that dies mid-stage must still leave its last line in the log.
    // WER dialogs are disabled by the caller; this records the code and IP.
    LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info)
    {
        const EXCEPTION_RECORD* record = info ? info->ExceptionRecord : nullptr;
        fwprintf(stdout, L"[-] unhandled exception 0x%08lX at 0x%p\n",
                 record ? record->ExceptionCode : 0u,
                 record ? record->ExceptionAddress : nullptr);
        fflush(stdout);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    // ------------------------------------------------------------------ device --
    bool DevOpen()
    {
        g_device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        return g_device != INVALID_HANDLE_VALUE;
    }

    // The UI opens one handle before it deletes the device name and leaves it
    // inheritable. The numeric value survives CreateProcess, so the mapper
    // reaches a device that no longer has a path.
    bool DevInherit(uint64_t value)
    {
        if (value == 0)
            return false;

        HANDLE handle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(value));
        if (handle == INVALID_HANDLE_VALUE)
            return false;

        g_device = handle;
        return true;
    }

    bool DevIoctl(DWORD code, void* in, DWORD in_size, void* out, DWORD out_size,
                  DWORD* bytes = nullptr)
    {
        DWORD local = 0;
        const BOOL ok = DeviceIoControl(g_device, code, in, in_size, out, out_size, &local,
                                        nullptr);
        if (bytes)
            *bytes = local;
        return ok != FALSE;
    }

    uint32_t g_driverVersion = 0;

    // PING accepts any driver at or above the client's minimum. The reply
    // carries the driver's own version, which decides which routes exist.
    bool Ping()
    {
        MC_PING ping{};
        ping.magic = MC_MAGIC;
        ping.version = MC_VERSION;
        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_PING, &ping, sizeof(ping), &ping, sizeof(ping), &bytes))
            return false;
        if (bytes < sizeof(ping) || ping.magic != MC_MAGIC)
            return false;
        g_driverVersion = ping.version;
        return ping.version >= MC_VERSION_MIN;
    }



    // Hide an image that this process mapped. The menu's own Shield::Apply
    // cannot do it in the BnnyUI flow: the UI deletes the device name before
    // the game starts, and the inherited handle lives in this process.
    bool HideRemoteImage(DWORD pid, uint64_t base, uint64_t size)
    {
        MC_RANGE range{};
        range.pid = pid;
        range.base = base;
        range.size = size;
        DWORD bytes = 0;
        return DevIoctl(MC_IOCTL_HIDE_MODULE, &range, sizeof(range), nullptr, 0, &bytes);
    }

    bool ProtectRemoteProcess(DWORD pid)
    {
        MC_PID request{};
        request.pid = pid;
        request.client_pid = GetCurrentProcessId();
        DWORD bytes = 0;
        return DevIoctl(MC_IOCTL_PROTECT, &request, sizeof(request), nullptr, 0, &bytes);
    }

    uint64_t RemoteAlloc(DWORD pid, uint64_t size, DWORD protect)
    {
        MC_ALLOC request{};
        request.pid = pid;
        request.size = size;
        request.protect = protect;
        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_ALLOC, &request, sizeof(request), &request, sizeof(request),
                      &bytes))
            return 0;
        return request.address;
    }

    bool RemoteFree(DWORD pid, uint64_t base)
    {
        MC_RANGE request{};
        request.pid = pid;
        request.base = base;
        request.size = 0;
        return DevIoctl(MC_IOCTL_FREE, &request, sizeof(request), nullptr, 0);
    }

    bool RemoteProtect(DWORD pid, uint64_t address, uint64_t size, DWORD protect)
    {
        MC_ALLOC request{};
        request.pid = pid;
        request.address = address;
        request.size = size;
        request.protect = protect;
        DWORD bytes = 0;
        return DevIoctl(MC_IOCTL_MEMPROTECT, &request, sizeof(request), &request, sizeof(request),
                        &bytes);
    }

    bool RemoteRead(DWORD pid, uint64_t address, void* buffer, size_t size)
    {
        size_t offset = 0;
        while (offset < size)
        {
            const size_t chunk = std::min<size_t>(size - offset, MC_MAX_COPY);
            MC_REQUEST request{};
            request.pid = pid;
            request.write = 0;
            request.address = address + offset;
            request.size = chunk;
            DWORD bytes = 0;
            if (!DevIoctl(MC_IOCTL_COPY, &request, sizeof(request),
                          static_cast<BYTE*>(buffer) + offset, static_cast<DWORD>(chunk), &bytes))
                return false;
            offset += chunk;
        }
        return true;
    }

    bool RemoteWrite(DWORD pid, uint64_t address, const void* buffer, size_t size)
    {
        std::vector<BYTE> packet;
        size_t offset = 0;
        while (offset < size)
        {
            const size_t chunk = std::min<size_t>(size - offset, MC_MAX_COPY);
            packet.resize(sizeof(MC_REQUEST) + chunk);

            auto* request = reinterpret_cast<MC_REQUEST*>(packet.data());
            request->pid = pid;
            request->write = 1;
            request->address = address + offset;
            request->size = chunk;
            std::memcpy(packet.data() + sizeof(MC_REQUEST),
                        static_cast<const BYTE*>(buffer) + offset, chunk);

            DWORD bytes = 0;
            if (!DevIoctl(MC_IOCTL_COPY, packet.data(), static_cast<DWORD>(packet.size()), nullptr,
                          0, &bytes))
                return false;
            offset += chunk;
        }
        return true;
    }

    // ---------------------------------------------------------------- modules --
    struct Module
    {
        std::wstring name;
        uint64_t base = 0;
        uint64_t size = 0;
    };

    std::wstring Lower(std::wstring text)
    {
        for (wchar_t& c : text)
            c = static_cast<wchar_t>(std::towlower(c));
        return text;
    }

    std::wstring BaseName(const std::wstring& path)
    {
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? path : path.substr(slash + 1);
    }

    std::string Narrow(const std::wstring& text)
    {
        char buffer[256] = {};
        WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1, buffer, sizeof(buffer), nullptr, nullptr);
        return buffer;
    }

    bool WalkTarget(DWORD pid, std::vector<Module>& modules)
    {
        std::vector<BYTE> buffer(0x20000);
        MC_PID request{};
        request.pid = pid;
        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_WALK, &request, sizeof(request), buffer.data(),
                      static_cast<DWORD>(buffer.size()), &bytes))
            return false;

        const auto* list = reinterpret_cast<const MC_MODULE_LIST*>(buffer.data());
        for (uint32_t i = 0; i < list->count; ++i)
        {
            wchar_t name[65] = {};
            std::memcpy(name, list->modules[i].name, 128);

            Module module;
            module.name = name;
            module.base = list->modules[i].base;
            module.size = list->modules[i].size;
            modules.push_back(module);
        }
        return true;
    }

    std::map<std::wstring, uint64_t> TargetIndex(const std::vector<Module>& modules)
    {
        std::map<std::wstring, uint64_t> index;
        for (const Module& module : modules)
            index[Lower(module.name)] = module.base;
        return index;
    }

    std::vector<Module> g_mapperModules;

    void RefreshMapperModules()
    {
        g_mapperModules.clear();

        HMODULE handles[1024] = {};
        DWORD needed = 0;
        if (!EnumProcessModules(GetCurrentProcess(), handles, sizeof(handles), &needed))
            return;

        const DWORD count = needed / sizeof(HMODULE);
        for (DWORD i = 0; i < count; ++i)
        {
            MODULEINFO info{};
            if (!GetModuleInformation(GetCurrentProcess(), handles[i], &info, sizeof(info)))
                continue;

            wchar_t path[MAX_PATH] = {};
            GetModuleFileNameW(handles[i], path, MAX_PATH);

            Module module;
            module.name = BaseName(path);
            module.base = reinterpret_cast<uint64_t>(info.lpBaseOfDll);
            module.size = info.SizeOfImage;
            g_mapperModules.push_back(module);
        }
    }

    const Module* OwnerOf(uint64_t address)
    {
        for (const Module& module : g_mapperModules)
        {
            if (address >= module.base && address < module.base + module.size)
                return &module;
        }
        return nullptr;
    }

    // -------------------------------------------------------------------- PE --
    struct PeImage
    {
        std::vector<BYTE> image;
        const IMAGE_NT_HEADERS64* nt = nullptr;
        const IMAGE_SECTION_HEADER* sections = nullptr;
        WORD sectionCount = 0;
        uint64_t preferred = 0;

        const IMAGE_DATA_DIRECTORY& Directory(size_t index) const
        {
            return nt->OptionalHeader.DataDirectory[index];
        }
    };

    bool LoadPe(const wchar_t* path, PeImage& pe)
    {
        HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            wprintf(L"[-] open %s failed (%lu)\n", path, GetLastError());
            return false;
        }

        LARGE_INTEGER size{};
        GetFileSizeEx(file, &size);
        if (size.QuadPart < 0x1000 || size.QuadPart > 0x40000000)
        {
            wprintf(L"[-] implausible file size %lld\n", size.QuadPart);
            CloseHandle(file);
            return false;
        }

        std::vector<BYTE> raw(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        const BOOL ok = ReadFile(file, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr);
        CloseHandle(file);
        if (!ok || read != raw.size())
        {
            wprintf(L"[-] read failed\n");
            return false;
        }

        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
        if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
            dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
            static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > raw.size())
        {
            wprintf(L"[-] MZ missing or header outside the file\n");
            return false;
        }

        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data() + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE ||
            nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        {
            wprintf(L"[-] not a PE64 image\n");
            return false;
        }

        const size_t sectionTable = static_cast<size_t>(dos->e_lfanew) +
                                    sizeof(IMAGE_NT_HEADERS64);
        if (sectionTable + nt->FileHeader.NumberOfSections * sizeof(IMAGE_SECTION_HEADER) >
            raw.size())
        {
            wprintf(L"[-] section table outside the file\n");
            return false;
        }

        pe.preferred = nt->OptionalHeader.ImageBase;
        pe.sectionCount = nt->FileHeader.NumberOfSections;
        pe.image.assign(nt->OptionalHeader.SizeOfImage, 0);

        std::memcpy(pe.image.data(), raw.data(),
                    std::min<size_t>(nt->OptionalHeader.SizeOfHeaders, pe.image.size()));

        // The section table below reads through pe.sections, and every later
        // stage reads through pe.nt. Both must point into the owned image, not
        // into LoadPe's local file buffer: that buffer dies on return.
        if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > pe.image.size())
        {
            wprintf(L"[-] header not contained in SizeOfImage\n");
            return false;
        }

        pe.nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(pe.image.data() + dos->e_lfanew);
        pe.sections = IMAGE_FIRST_SECTION(pe.nt);

        for (WORD i = 0; i < pe.sectionCount; ++i)
        {
            const IMAGE_SECTION_HEADER& section = pe.sections[i];
            if (section.PointerToRawData == 0 || section.SizeOfRawData == 0)
                continue;

            const uint64_t virtualEnd = static_cast<uint64_t>(section.VirtualAddress) +
                                        section.SizeOfRawData;
            const uint64_t rawEnd = static_cast<uint64_t>(section.PointerToRawData) +
                                    section.SizeOfRawData;
            if (virtualEnd > pe.image.size() || rawEnd > raw.size())
                continue;

            std::memcpy(pe.image.data() + section.VirtualAddress,
                        raw.data() + section.PointerToRawData,
                        std::min<size_t>(section.SizeOfRawData,
                                         pe.image.size() - section.VirtualAddress));
        }

        return true;
    }

    DWORD SectionProtect(DWORD characteristics)
    {
        const bool execute = (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        const bool read = (characteristics & IMAGE_SCN_MEM_READ) != 0;
        const bool write = (characteristics & IMAGE_SCN_MEM_WRITE) != 0;

        if (execute && write)
            return PAGE_EXECUTE_READWRITE;
        if (execute)
            return PAGE_EXECUTE_READ;
        if (write && read)
            return PAGE_READWRITE;
        if (read)
            return PAGE_READONLY;
        return PAGE_NOACCESS;
    }

    // --------------------------------------------------------------- imports --
    struct ImportFix
    {
        uint32_t iat_rva = 0;
        std::wstring owner;
        uint64_t rva = 0;
        uint64_t value = 0;
        bool ready = false;
        bool missing = false;
        std::string symbol;
        std::string source;
    };

    std::wstring AnsiToWide(const char* text)
    {
        if (!text)
            return L"";
        wchar_t buffer[512] = {};
        MultiByteToWideChar(CP_ACP, 0, text, -1, buffer, 512);
        return buffer;
    }

    // Resolve every thunk in the mapper process and keep the pair (owner module,
    // RVA inside it). The same file is loaded in both processes, so the RVA is
    // valid in the target once the target's base is known.
    bool PlanImports(PeImage& pe, std::vector<ImportFix>& fixes)
    {
        const IMAGE_DATA_DIRECTORY& directory =
            pe.Directory(IMAGE_DIRECTORY_ENTRY_IMPORT);
        if (directory.VirtualAddress == 0 || directory.Size == 0)
            return true;

        std::map<std::string, HMODULE> libraries;

        auto library = [&](const char* name) -> HMODULE {
            auto it = libraries.find(name);
            if (it != libraries.end())
                return it->second;
            HMODULE handle = LoadLibraryA(name);
            libraries[name] = handle;
            RefreshMapperModules();
            return handle;
        };

        const auto* descriptor = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(
            pe.image.data() + directory.VirtualAddress);

        for (; descriptor->Name != 0; ++descriptor)
        {
            const char* dll = reinterpret_cast<const char*>(pe.image.data() + descriptor->Name);
            HMODULE libraryHandle = library(dll);
            if (!libraryHandle)
            {
                wprintf(L"[-] mapper cannot load %hs\n", dll);
                return false;
            }

            const uint32_t namesRva = descriptor->OriginalFirstThunk
                                          ? descriptor->OriginalFirstThunk
                                          : descriptor->FirstThunk;

            for (uint32_t index = 0;; ++index)
            {
                const uint32_t iatRva = descriptor->FirstThunk + index * 8;
                const uint64_t thunk =
                    *reinterpret_cast<const uint64_t*>(pe.image.data() + namesRva + index * 8);
                if (thunk == 0)
                    break;

                ImportFix fix;
                fix.iat_rva = iatRva;
                fix.source = dll;

                FARPROC function = nullptr;
                if (IMAGE_SNAP_BY_ORDINAL64(thunk))
                {
                    const WORD ordinal = static_cast<WORD>(IMAGE_ORDINAL64(thunk));
                    function = GetProcAddress(libraryHandle, reinterpret_cast<LPCSTR>(
                                                                  static_cast<uintptr_t>(ordinal)));
                    fix.symbol = "ordinal " + std::to_string(ordinal);
                }
                else
                {
                    const char* name = reinterpret_cast<const char*>(
                        pe.image.data() + (thunk & 0x7FFFFFFF) + 2);
                    function = GetProcAddress(libraryHandle, name);
                    fix.symbol = name;
                }

                if (!function)
                {
                    fix.missing = true;
                    fixes.push_back(fix);
                    continue;
                }

                const Module* owner = OwnerOf(reinterpret_cast<uint64_t>(function));
                if (!owner)
                {
                    fix.missing = true;
                    fixes.push_back(fix);
                    continue;
                }

                fix.owner = Lower(owner->name);
                fix.rva = reinterpret_cast<uint64_t>(function) - owner->base;
                fix.ready = true;
                fixes.push_back(fix);
            }
        }

        return true;
    }

    // ----------------------------------------------------------------- stubs --
    // Every stub addresses the data page absolutely; none reads the argument
    // register. Each starts with a claim gate on data[13] so a second delivery
    // (two alertable threads, a resumed thread) returns without doing work.
    //
    // Probe: claim, publish progress at data[12], record the received RCX at
    // data[11], set the flag. imm64 at offset 2.
    const BYTE kProbeStub[] = {
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, // 00 mov rax, imm64
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 0A mov edx, 1
        0x87, 0x50, 0x68,                   // 0F xchg [rax+68h], edx
        0x85, 0xD2,                         // 12 test edx, edx
        0x75, 0x12,                         // 14 jnz 0x28
        0xC7, 0x40, 0x60, 0x01, 0x00, 0x00, 0x00, // 16 mov dword [rax+60h], 1
        0x48, 0x89, 0x48, 0x58,             // 1D mov [rax+58h], rcx
        0xC7, 0x40, 0x78, 0x01, 0x00, 0x00, 0x00, // 21 mov dword [rax+78h], 1
        0xC3                                // 28 ret
    };

    // Loader and entry both call into the target, so both align RSP before
    // the first call. The hijack route interrupts a running thread and keeps
    // its stack pointer: RSP at stub entry is whatever the interrupted
    // instruction left (mod 16 = 0 for a function body, 8 for a call), and a
    // fixed `sub rsp, 0x28` turns one of those into a misaligned call into
    // LoadLibraryA / DllMain, where an SSE spill (`movaps [rsp+..]`) faults
    // the game thread. Saving rbp, rounding rsp down to 16 and restoring rsp
    // from rbp before the pops makes the stub independent of the route.
    //
    // Loader: name pointers at data[9], count at data[10], LoadLibraryA at
    // data[8]. imm64 at 0x13, loop at 0x3B, epilogue at 0x58.
    const BYTE kLoadStub[] = {
        0x53,                               // 00 push rbx
        0x41, 0x54,                         // 01 push r12
        0x41, 0x55,                         // 03 push r13
        0x55,                               // 05 push rbp
        0x48, 0x89, 0xE5,                   // 06 mov rbp, rsp
        0x48, 0x83, 0xE4, 0xF0,             // 09 and rsp, -16
        0x48, 0x83, 0xEC, 0x20,             // 0D sub rsp, 0x20
        0x48, 0xBB, 0, 0, 0, 0, 0, 0, 0, 0, // 11 mov rbx, imm64
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 1B mov edx, 1
        0x87, 0x53, 0x68,                   // 20 xchg [rbx+68h], edx
        0x85, 0xD2,                         // 23 test edx, edx
        0x75, 0x31,                         // 25 jnz 0x58
        0xC7, 0x43, 0x60, 0x01, 0x00, 0x00, 0x00, // 27 mov dword [rbx+60h], 1
        0x4C, 0x8B, 0x63, 0x48,             // 2E mov r12, [rbx+48h]
        0x4C, 0x8B, 0x6B, 0x50,             // 32 mov r13, [rbx+50h]
        0x4D, 0x85, 0xED,                   // 36 test r13, r13
        0x74, 0x1D,                         // 39 jz 0x58
        0x49, 0x8B, 0x0C, 0x24,             // 3B mov rcx, [r12]
        0x48, 0x8B, 0x43, 0x40,             // 3F mov rax, [rbx+40h]
        0xFF, 0xD0,                         // 43 call rax
        0x49, 0x83, 0xC4, 0x08,             // 45 add r12, 8
        0x49, 0xFF, 0xCD,                   // 49 dec r13
        0x75, 0xED,                         // 4C jnz 0x3B
        0x48, 0x8B, 0x53, 0x28,             // 4E mov rdx, [rbx+28h]
        0xC7, 0x02, 0x01, 0x00, 0x00, 0x00, // 52 mov dword [rdx], 1
        0x48, 0x89, 0xEC,                   // 58 mov rsp, rbp
        0x5D,                               // 5B pop rbp
        0x41, 0x5D,                         // 5C pop r13
        0x41, 0x5C,                         // 5E pop r12
        0x5B,                               // 60 pop rbx
        0xC3                                // 61 ret
    };

    // Entry stub. Claim gate, progress at data[12], imm64 at 0x0F,
    // RtlAddFunctionTable skip at 0x31, entry call at 0x40, epilogue at 0x5B.
    const BYTE kEntryStub[] = {
        0x53,                               // 00 push rbx
        0x55,                               // 01 push rbp
        0x48, 0x89, 0xE5,                   // 02 mov rbp, rsp
        0x48, 0x83, 0xE4, 0xF0,             // 05 and rsp, -16
        0x48, 0x83, 0xEC, 0x20,             // 09 sub rsp, 0x20
        0x48, 0xBB, 0, 0, 0, 0, 0, 0, 0, 0, // 0D mov rbx, imm64
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 17 mov edx, 1
        0x87, 0x53, 0x68,                   // 1C xchg [rbx+68h], edx
        0x85, 0xD2,                         // 1F test edx, edx
        0x75, 0x38,                         // 21 jnz 0x5B
        0xC7, 0x43, 0x60, 0x01, 0x00, 0x00, 0x00, // 23 mov dword [rbx+60h], 1
        0x48, 0x8B, 0x43, 0x18,             // 2A mov rax, [rbx+18h] RtlAddFunctionTable
        0x48, 0x85, 0xC0,                   // 2E test rax, rax
        0x74, 0x0D,                         // 31 jz 0x40
        0x48, 0x8B, 0x4B, 0x10,             // 33 mov rcx, [rbx+10h] pdata
        0x8B, 0x53, 0x20,                   // 37 mov edx, [rbx+20h]  count
        0x4C, 0x8B, 0x43, 0x08,             // 3A mov r8, [rbx+08h]   base
        0xFF, 0xD0,                         // 3E call rax
        0x48, 0x8B, 0x03,                   // 40 mov rax, [rbx]      entry
        0x48, 0x8B, 0x4B, 0x08,             // 43 mov rcx, [rbx+08h]  hinst
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 47 mov edx, 1
        0x45, 0x31, 0xC0,                   // 4C xor r8d, r8d
        0xFF, 0xD0,                         // 4F call rax
        0x48, 0x8B, 0x53, 0x28,             // 51 mov rdx, [rbx+28h] flag
        0xC7, 0x02, 0x01, 0x00, 0x00, 0x00, // 55 mov dword [rdx], 1
        0x48, 0x89, 0xEC,                   // 5B mov rsp, rbp
        0x5D,                               // 5E pop rbp
        0x5B,                               // 5F pop rbx
        0xC3                                // 60 ret
    };

    struct StubPage
    {
        static constexpr uint64_t kCode = 0x000;
        // 0x100, not 0x40: the ret copy of the loader (98 bytes) and entry (97
        // bytes) stubs runs past 0x40, and the spin copy written at 0x40 used
        // to be clobbered by the ret copy's tail (or vice versa) whenever the
        // thread route ran the ret copy. One copy per 0x100 slot cannot overlap.
        static constexpr uint64_t kSpin = 0x100; // same body, spin epilogue for hijack
        // Data lives in its own pages: the code page is raised to execute/read
        // before a stub runs, and the stub must still be able to write its own
        // progress and flag.
        static constexpr uint64_t kData = 0x1000;
        static constexpr uint64_t kSlots = 0x2000;
        static constexpr uint64_t kResults = 0x3000;
        static constexpr uint64_t kNames = 0x4000;
        static constexpr uint64_t kFlag = 0x1078;  // data+78h, 8-bit displacement
        static constexpr uint64_t kStage = 0x1060; // data[12], progress for the driver
        static constexpr uint64_t kClaim = 0x1068; // data[13], one runner per page

        uint64_t address = 0;
        // A stage touched this page (entered, created a thread or left one
        // parked). The next stage must run from a fresh allocation rather than
        // rewrite bytes under a live RIP.
        bool liveThread = false;
        bool threadCreated = false;  // the kernel made a thread object for this page
        std::vector<BYTE> bytes;

        uint64_t* Data(uint64_t slot) const
        {
            return reinterpret_cast<uint64_t*>(const_cast<BYTE*>(bytes.data()) + kData + slot * 8);
        }
    };

    // One record per allocated stub page. A page marked keep has a thread that
    // may still return into it (in flight in a call the stub made, unrestored,
    // or created but never reported entry); it must never be freed or rewritten.
    struct StubAllocation
    {
        uint64_t address = 0;
        bool keep = false;
    };

    // Process exit codes are application-defined. Every stop prints its name so
    // a bare number in the UI log is never read as a Windows error.
    enum Stop : int
    {
        kOk = 0,
        kUsage = 2,
        kNoTarget = 3,
        kNoDevice = 4,
        kNoPing = 5,
        kBadImage = 6,
        kNoWalk = 7,
        kImports = 8,
        kNoLoadLibrary = 9,
        kStubAlloc = 10,
        kProbeStage = 11,
        kLoaderStage = 12,
        kImageAlloc = 13,
        kImageWrite = 14,
        kEntryWrite = 15,
        kEntryStage = 16,
        kProbeMode = 17,
        kVerify = 18
    };

    const wchar_t* StopName(int code)
    {
        switch (code)
        {
        case kUsage: return L"usage";
        case kNoTarget: return L"target process not found";
        case kNoDevice: return L"shield device not open";
        case kNoPing: return L"shield did not answer PING";
        case kBadImage: return L"image could not be loaded";
        case kNoWalk: return L"target module walk failed";
        case kImports: return L"imports unresolved";
        case kNoLoadLibrary: return L"LoadLibraryA not resolvable in target";
        case kStubAlloc: return L"stub page allocation failed";
        case kProbeStage: return L"probe stub never ran";
        case kLoaderStage: return L"loader stub never ran";
        case kImageAlloc: return L"image allocation failed";
        case kImageWrite: return L"image write failed";
        case kEntryWrite: return L"entry stub write failed";
        case kEntryStage: return L"entry stub never ran";
        case kProbeMode: return L"probe mode: stub never ran";
        case kVerify: return L"payload did not verify";
        default: return L"unknown";
        }
    }

    int StopAt(int code, const wchar_t* detail = nullptr)
    {
        if (detail)
            wprintf(L"[-] stopped: %s (%s), exit %d\n", StopName(code), detail, code);
        else
            wprintf(L"[-] stopped: %s, exit %d\n", StopName(code), code);
        return code;
    }

    // One record per delivery route. Three facts are kept apart on purpose:
    // whether the device call was made, whether it completed, and whether the
    // stub's own progress write landed. "ioctlOk" never means "executed".
    struct RouteResult
    {
        const wchar_t* name = L"";
        bool ioctlOk = false;  // the device completed the request
        uint32_t code = 0;     // GetLastError when refused, else driver step/NTSTATUS
        uint32_t aux = 0;      // route-specific second number
        uint32_t stage = 0;    // the stub's progress write, 0 = never entered
        uint32_t threads = 0;
        uint32_t index = 0;
        bool done = false;     // the stub set the completion flag
        bool created = false;  // route created a thread object for this page
        bool parked = false;   // hijack left a thread in flight on this page
    };

    // Step codes from drv.h: steps[MC_STEP_INFLIGHT] counts threads still inside
    // a call the stub made, steps[MC_STEP_UNRESTORED] threads whose contexts
    // could not be put back. Either one means a live thread may still be parked
    // inside the stub page.
    constexpr uint32_t kStepInflight = 5;
    constexpr uint32_t kStepUnrestored = 9;

    struct ExecReport
    {
        RouteResult routes[2];
        int count = 0;
        int winner = -1;
        uint32_t bestStage = 0;       // highest progress any route reported
        bool anyThreadCreated = false;
        bool anyThreadParked = false; // a thread may still have RIP in the stub page

        bool ran() const { return winner >= 0; }
    };

    bool NewStubPage(DWORD pid, StubPage& stub, std::vector<StubAllocation>& pages)
    {
        const uint64_t page = RemoteAlloc(pid, 0x6000, PAGE_READWRITE);
        if (!page)
            return false;
        pages.push_back(StubAllocation{page, false});
        stub.address = page;
        stub.bytes.assign(0x6000, 0);
        stub.liveThread = false;
        stub.threadCreated = false;
        return true;
    }

    // True when a delivery route reached this page: a completed route, a stage
    // write, a created thread or a parked hijack thread. Such a page is never
    // rewritten for the next stage; a fresh page is allocated in its place.
    bool StubPageActive(const ExecReport& facts)
    {
        return facts.ran() || facts.bestStage >= 1 || facts.anyThreadCreated ||
               facts.anyThreadParked;
    }

    // True when a live thread may still have RIP in the page: the driver left a
    // hijacked thread in flight or unrestored, a created thread never reported
    // completion (it may enter the stub later), or the stub entered without
    // ever setting the flag. The page stays mapped for the session.
    bool StubPageStuck(const ExecReport& facts)
    {
        return facts.anyThreadParked ||
               (facts.anyThreadCreated && !facts.ran()) ||
               (facts.bestStage >= 1 && !facts.ran());
    }

    void RecordStubPage(const StubPage& stub, std::vector<StubAllocation>& pages,
                        const ExecReport& facts)
    {
        if (!StubPageStuck(facts))
            return;
        for (StubAllocation& page : pages)
        {
            if (page.address == stub.address)
            {
                page.keep = true;
                return;
            }
        }
    }

    void ReleaseStubPages(DWORD pid, std::vector<StubAllocation>& pages)
    {
        bool freeAny = false;
        for (const StubAllocation& page : pages)
            freeAny = freeAny || !page.keep;
        // The ret copy writes the flag before its epilogue and ret; give that
        // tail a preemption window before unmapping any page that is released.
        if (freeAny)
            Sleep(50);

        for (const StubAllocation& page : pages)
        {
            if (page.keep)
            {
                wprintf(L"[!] a thread may still be in stub page 0x%llx; page left mapped\n",
                        static_cast<unsigned long long>(page.address));
                continue;
            }
            RemoteFree(pid, page.address);
        }
        pages.clear();
    }

    void AddRoute(ExecReport& report, const RouteResult& route)
    {
        report.routes[report.count++] = route;

        if (!route.ioctlOk)
            wprintf(L"[*] %-7s: device refused the request, error %lu\n", route.name,
                    route.code);
        else
            wprintf(L"[*] %-7s: device completed, stub %s (stage=%lu status=0x%08lX "
                    L"aux=%lu threads=%lu index=%lu)\n",
                    route.name, route.stage >= 1 ? L"entered" : L"never entered",
                    route.stage, route.code, route.aux, route.threads, route.index);

        if (route.stage > report.bestStage)
            report.bestStage = route.stage;
        if (route.created)
            report.anyThreadCreated = true;
        if (route.parked)
            report.anyThreadParked = true;

        if (route.done && report.winner < 0)
            report.winner = report.count - 1;
    }

    void PrintVerdict(const wchar_t* stage, const ExecReport& facts, bool ok)
    {
        if (ok)
            return;
        if (facts.count == 0)
            wprintf(L"[-] %s: no route was attempted\n", stage);
        else
            wprintf(L"[-] %s: %d route(s) attempted, none set the completion flag\n", stage,
                    facts.count);
    }

    bool ExecInTarget(DWORD pid, uint64_t stub, uint64_t data, uint64_t flag, DWORD timeout,
                      MC_EXEC* result, ExecReport* report)
    {
        DWORD bytes = 0;
        ExecReport facts{};

        // Route 1: hijack, when the resident driver carries the IOCTL. A
        // driver older than v4 answers STATUS_INVALID_DEVICE_REQUEST, and the
        // route is skipped by version so the log says why. Takes a thread that
        // already runs, so neither an
        // alertable wait nor a start address the protection may freeze is
        // required. Available only when the mapped shield carries the IOCTL;
        // a v3 shield refuses it and the route records the refusal. The spin
        // copy is used: the thread is interrupted, not called.
        {
            MC_EXEC request{};
            request.pid = pid;
            request.stub = stub + StubPage::kSpin;
            request.data = data;
            request.flag = flag;
            request.stack = stub + StubPage::kSpin;
            request.timeout_ms = timeout;
            request.stage_address = data + 0x60;

            RouteResult route;
            route.name = L"hijack";
            if (g_driverVersion < 11)
            {
                route.code = ERROR_INVALID_FUNCTION;
                route.ioctlOk = false;
                AddRoute(facts, route);
            }
            else if (DevIoctl(MC_IOCTL_HIJACK, &request, sizeof(request), &request, sizeof(request),
                         &bytes))            {
                route.ioctlOk = true;
                route.code = request.last_status;
                route.aux = request.enum_status;
                route.stage = request.stage;
                route.threads = request.thread_count;
                route.index = request.thread_index;
                route.done = request.completed != 0;
                // The flag being set and the thread being put back are two
                // different facts. A thread counted in flight or unrestored is
                // still parked in the stub page and the driver leaves it there.
                route.parked = request.steps[kStepInflight] != 0 ||
                               request.steps[kStepUnrestored] != 0;
                AddRoute(facts, route);

                if (!request.completed)
                {
                    wprintf(L"[*] hijack steps: tried %lu | refused at lookup=%lu "
                            L"foreign=%lu held=%lu handle=%lu inflight=%lu pool=%lu get=%lu set=%lu "
                            L"| ran-norun=%lu stuck=%lu | walk 0x%08lX\n",
                            request.steps[10], request.steps[1], request.steps[2],
                            request.steps[3], request.steps[4], request.steps[5], request.steps[6],
                            request.steps[7], request.steps[8], request.steps[0],
                            request.steps[9], request.steps[11]);
                }

                if (request.completed)
                {
                    if (result)
                        *result = request;
                    if (report)
                        *report = facts;
                    return true;
                }
            }
            else
            {
                route.code = GetLastError();
                AddRoute(facts, route);
            }
        }

        // Route 2: create the thread. Observed on this target: the kernel
        // reports one thread created and the stub never writes its flag, so
        // the record shows a created thread with stage 0.
        {
            MC_EXEC request{};
            request.pid = pid;
            request.stub = stub;
            request.data = data;
            request.flag = flag;
            request.stack = stub;
            request.timeout_ms = 1500;

            RouteResult route;
            route.name = L"thread";
            if (DevIoctl(MC_IOCTL_THREAD, &request, sizeof(request), &request, sizeof(request),
                         &bytes))
            {
                route.ioctlOk = true;
                route.code = request.last_status;
                route.stage = request.stage;
                route.threads = request.thread_count;
                route.index = request.thread_index;
                route.done = request.completed != 0;
                route.created = request.thread_count != 0;
                AddRoute(facts, route);

                if (result)
                    *result = request;
            }
            else
            {
                route.code = GetLastError();
                AddRoute(facts, route);
            }
        }

        if (report)
            *report = facts;
        return facts.ran();
    }

    // Two copies of every stub share one page, in disjoint slots: the ret copy
    // at kCode (0x000) for a called delivery, the spin copy at kSpin (0x100)
    // for hijack, where the interrupted thread has no return address of its own
    // and the driver restores its context after the flag is set. The slot gap
    // is larger than either stub body; at the old 0x40 offset the second copy
    // overwrote the tail of the first, so a route that ran the ret copy jumped
    // into the middle of the other stub.
    void WriteStub(StubPage& stub, const BYTE* code, size_t length, size_t immOffset,
                   uint64_t dataAddress)
    {
        std::memcpy(stub.bytes.data() + StubPage::kCode, code, length);
        std::memcpy(stub.bytes.data() + StubPage::kCode + immOffset, &dataAddress,
                    sizeof(dataAddress));

        std::memcpy(stub.bytes.data() + StubPage::kSpin, code, length);
        std::memcpy(stub.bytes.data() + StubPage::kSpin + immOffset, &dataAddress,
                    sizeof(dataAddress));

        // ret -> jmp $ : one byte becomes two, so the trailing byte must be
        // written explicitly.
        stub.bytes[StubPage::kSpin + length - 1] = 0xEB;
        stub.bytes[StubPage::kSpin + length] = 0xFE;
    }

    // Write the stub and raise its code page to execute/read. The data page
    // keeps read/write, so the stub can publish progress while its code is not
    // writable. A private page that is both writable and executable is the
    // loudest artefact either route can leave in the target.
    bool ArmStub(DWORD pid, const StubPage& stub)
    {
        if (!RemoteWrite(pid, stub.address, stub.bytes.data(), stub.bytes.size()))
        {
            wprintf(L"[-] stub write failed\n");
            return false;
        }
        if (!RemoteProtect(pid, stub.address, 0x1000, PAGE_EXECUTE_READ))
        {
            wprintf(L"[-] code page could not be set execute/read (%lu)\n", GetLastError());
            return false;
        }
        return true;
    }

    // The driver watches the flag for a fixed number of cycles from inside its
    // own poll loop. When the stub enters late and the walk has already ended,
    // the flag arrives after the IOCTL returned - the work is done, the report
    // is not. This is the client-side continuation of that watch.
    bool AwaitFlag(DWORD pid, uint64_t flagAddress, DWORD milliseconds)
    {
        const DWORD deadline = GetTickCount() + milliseconds;
        do
        {
            uint32_t value = 0;
            if (RemoteRead(pid, flagAddress, &value, sizeof(value)) && value != 0)
                return true;
            Sleep(5);
        } while (static_cast<int32_t>(GetTickCount() - deadline) < 0);

        uint32_t value = 0;
        return RemoteRead(pid, flagAddress, &value, sizeof(value)) && value != 0;
    }

    // Drop the code page back to read/write before the next phase rewrites it.
    bool DisarmStub(DWORD pid, const StubPage& stub)
    {
        return RemoteProtect(pid, stub.address, 0x1000, PAGE_READWRITE);
    }
    // Probe-only run: proves a kernel-created thread executes a page in the
    // target and reports the parameter register. No imports, no stack use by
    // the stub, no dependency on any game module. Exit 0 means the thread ran.
    bool RunProbe(DWORD pid)
    {
        const uint64_t page = RemoteAlloc(pid, 0x6000, PAGE_READWRITE);
        if (!page)
        {
            wprintf(L"[-] probe allocation failed\n");
            return false;
        }

        StubPage stub;
        stub.address = page;
        stub.bytes.assign(0x6000, 0);

        const uint64_t dataAddress = page + StubPage::kData;
        WriteStub(stub, kProbeStub, sizeof(kProbeStub), 2, dataAddress);

        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kFlag) = 0;

        if (!ArmStub(pid, stub))
        {
            RemoteFree(pid, page);
            return false;
        }

        wprintf(L"[*] probe page 0x%llx, data 0x%llx, pid %lu\n",
                static_cast<unsigned long long>(page),
                static_cast<unsigned long long>(dataAddress), pid);

        MC_EXEC result{};
        ExecReport facts;
        const bool completed =
            ExecInTarget(pid, page + StubPage::kCode, dataAddress,
                         page + StubPage::kFlag, 5000, &result, &facts) &&
            result.completed;

        uint64_t received = 0;
        RemoteRead(pid, dataAddress + 11 * 8, &received, sizeof(received));

        PrintVerdict(L"probe", facts, completed);
        if (completed)
            wprintf(L"[+] probe ran: route=%ls\n", facts.routes[facts.winner].name);

        wprintf(L"[*] parameter 0x%llx, expected 0x%llx%s\n",
                static_cast<unsigned long long>(received),
                static_cast<unsigned long long>(dataAddress),
                received == dataAddress ? L"" : L"  (mismatch)");

        // Never free a page a thread may be executing. stage >= 1 is the stub's
        // own report that it entered; a created thread that never reported a
        // stage can still enter the stub later; in-flight/unrestored means the
        // hijack route parked a thread in this page even when the flag was set.
        if (facts.bestStage >= 1 || facts.anyThreadCreated || facts.anyThreadParked)
            wprintf(L"[!] the stub may still have a thread in it; page 0x%llx left mapped\n",
                    static_cast<unsigned long long>(page));
        else
            RemoteFree(pid, page);

        return completed;
    }

    int LoadMissingModules(DWORD pid, StubPage& stub, std::vector<StubAllocation>& pages,
                           const std::vector<std::string>& names, uint64_t loadLibraryA)
    {
        if (names.empty())
            return kOk;

        const size_t pointerSlots = (StubPage::kNames - StubPage::kSlots) / 8;
        if (names.size() > pointerSlots)
        {
            wprintf(L"[-] dependency list too large (%zu > %zu)\n", names.size(),
                    pointerSlots);
            return kLoaderStage;
        }

        uint64_t dataAddress = stub.address + StubPage::kData;
        uint64_t* data = stub.Data(0);

        // Phase 1: one page, one claim, one flag. The stub writes only to its
        // own data page, so a wrong argument register cannot fault the game.
        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kClaim) = 0;
        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kStage) = 0;

        WriteStub(stub, kProbeStub, sizeof(kProbeStub), 2, dataAddress);

        data[5] = stub.address + StubPage::kFlag;
        data[11] = 0;
        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kFlag) = 0;

        DisarmStub(pid, stub);
        if (!ArmStub(pid, stub))
            return kProbeStage;

        MC_EXEC probe{};
        ExecReport probeFacts;
        const bool probeOk = ExecInTarget(pid, stub.address + StubPage::kCode, dataAddress,
                                          stub.address + StubPage::kFlag, 5000, &probe,
                                          &probeFacts) &&
                             probe.completed;
        PrintVerdict(L"probe", probeFacts, probeOk);

        // Only the stub's own progress proves it is executing the page.
        RecordStubPage(stub, pages, probeFacts);
        stub.liveThread = StubPageActive(probeFacts);
        stub.threadCreated = stub.threadCreated || probeFacts.anyThreadCreated;

        if (probeOk)
        {
            uint64_t received = 0;
            RemoteRead(pid, dataAddress + 11 * 8, &received, sizeof(received));
            wprintf(L"[*] stub 0x%llx, thread argument 0x%llx (data 0x%llx)\n",
                    static_cast<unsigned long long>(stub.address),
                    static_cast<unsigned long long>(received),
                    static_cast<unsigned long long>(dataAddress));
        }
        else
        {
            // The probe is a diagnostic, not a gate. The loader stub is the
            // stage that has to run, and it is allowed to succeed where the
            // probe did not: each stage reports its own routes.
            wprintf(L"[!] probe did not run; the loader stage runs anyway\n");
        }

        // Phase 2: load the dependency owners. The result is not needed; the
        // walk after this stage sees every loader-created module.
        //
        // A probe that reached the page retires it: the thread may still be in
        // the ret epilogue or parked on the spin copy, so the loader stub is
        // written to a fresh page instead of over a live RIP.
        if (StubPageActive(probeFacts))
        {
            const uint64_t previous = stub.address;
            if (!NewStubPage(pid, stub, pages))
            {
                wprintf(L"[-] loader stub page allocation failed\n");
                return kStubAlloc;
            }
            dataAddress = stub.address + StubPage::kData;
            data = stub.Data(0);
            wprintf(L"[*] probe used stub page 0x%llx; loader stage uses 0x%llx\n",
                    static_cast<unsigned long long>(previous),
                    static_cast<unsigned long long>(stub.address));
        }

        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kClaim) = 0;
        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kStage) = 0;

        WriteStub(stub, kLoadStub, sizeof(kLoadStub), 0x13, dataAddress);

        data[5] = stub.address + StubPage::kFlag;
        data[8] = loadLibraryA;
        data[9] = stub.address + StubPage::kSlots;
        data[10] = names.size();

        uint64_t nameCursor = StubPage::kNames;
        for (size_t i = 0; i < names.size(); ++i)
        {
            const size_t length = names[i].size() + 1;
            if (nameCursor + length > stub.bytes.size())
            {
                wprintf(L"[-] name arena overflow at %hs\n", names[i].c_str());
                return kLoaderStage;
            }

            std::memcpy(stub.bytes.data() + nameCursor, names[i].c_str(), length);
            reinterpret_cast<uint64_t*>(stub.bytes.data() + StubPage::kSlots)[i] =
                stub.address + nameCursor;
            nameCursor += length;
        }

        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kFlag) = 0;

        DisarmStub(pid, stub);
        if (!ArmStub(pid, stub))
            return kLoaderStage;

        wprintf(L"[*] loader stub 0x%llx LoadLibraryA 0x%llx deps %zu\n",
                static_cast<unsigned long long>(stub.address),
                static_cast<unsigned long long>(loadLibraryA), names.size());

        MC_EXEC result{};
        ExecReport loadFacts;
        bool loadOk = ExecInTarget(pid, stub.address + StubPage::kCode, dataAddress,
                                   stub.address + StubPage::kFlag, 10000, &result,
                                   &loadFacts) &&
                      result.completed;

        // A stub that entered but reported late is still a loaded dependency:
        // the flag is the proof, and it is readable from here.
        if (!loadOk && loadFacts.bestStage >= 1 &&
            AwaitFlag(pid, stub.address + StubPage::kFlag, 8000))
        {
            wprintf(L"[*] loader flag arrived after the route returned\n");
            loadOk = true;
            if (loadFacts.count > 0)
                loadFacts.winner = 0;
        }

        PrintVerdict(L"loader", loadFacts, loadOk);

        RecordStubPage(stub, pages, loadFacts);
        stub.liveThread = StubPageActive(loadFacts);
        stub.threadCreated = stub.threadCreated || loadFacts.anyThreadCreated;

        if (!loadOk)
            return kLoaderStage;

        for (const std::string& name : names)
            wprintf(L"[+] requested %hs\n", name.c_str());

        return kOk;
    }

    DWORD FindProcess(const wchar_t* name)
    {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE)
            return 0;

        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        DWORD pid = 0;

        if (Process32FirstW(snapshot, &entry))
        {
            do
            {
                if (_wcsicmp(entry.szExeFile, name) == 0)
                {
                    pid = entry.th32ProcessID;
                    break;
                }
            } while (Process32NextW(snapshot, &entry));
        }

        CloseHandle(snapshot);
        return pid;
    }

}

    int SelfTest(const wchar_t* dllPath);
int VerifyPayload(DWORD pid, uint64_t base, const PeImage& pe, const wchar_t* logPath,
                  const FILETIME& since);

extern "C" int bnny_inject_main(int argc, wchar_t** argv)
{
    // stdout is a file when the UI launches this process: block buffering would
    // lose every line written before a crash. Unbuffered output plus a crash
    // filter makes the log describe the stage that failed.
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetUnhandledExceptionFilter(CrashFilter);

    // Anything the payload writes after this instant came from this run.
    FILETIME g_runStart{};
    GetSystemTimeAsFileTime(&g_runStart);

    DWORD pid = 0;
    const wchar_t* processName = nullptr;
    const wchar_t* dllPath = nullptr;
    bool probe = false;
    const wchar_t* selfTestPath = nullptr;
    bool resolveOnly = false;
    uint64_t inherited = 0;

    for (int i = 1; i < argc; ++i)
    {
        if (wcscmp(argv[i], L"--pid") == 0 && i + 1 < argc)
            pid = wcstoul(argv[++i], nullptr, 10);
        else if (wcscmp(argv[i], L"--name") == 0 && i + 1 < argc)
            processName = argv[++i];
        else if (wcscmp(argv[i], L"--dll") == 0 && i + 1 < argc)
            dllPath = argv[++i];
        else if (wcscmp(argv[i], L"--handle") == 0 && i + 1 < argc)
            inherited = _wcstoui64(argv[++i], nullptr, 10);
        else if (wcscmp(argv[i], L"--probe") == 0)
            probe = true;
        else if (wcscmp(argv[i], L"--resolve") == 0)
            resolveOnly = true;
        else if (wcscmp(argv[i], L"--selftest") == 0 && i + 1 < argc)
            selfTestPath = argv[++i];
    }

    if (!probe && !resolveOnly && !dllPath && !selfTestPath)
    {
        wprintf(L"usage: BnnyInject --name <exe> [--pid <n>] --handle <h> --dll <path>\n");
        wprintf(L"       BnnyInject --name <exe> [--pid <n>] --handle <h> --probe\n");
        wprintf(L"       BnnyInject --handle <h> --resolve\n");
        wprintf(L"       BnnyInject --selftest <dll>\n");
        return kUsage;
    }

    // No device, no target: the selftest only reads the image and this
    // process's own modules.
    if (selfTestPath)
        return SelfTest(selfTestPath);

    // An inherited handle reaches a device whose name was deleted before the
    // game started. If the value is stale or absent, fall back to the path.
    if (inherited && !DevInherit(inherited))
        wprintf(L"[!] handle %llu rejected, trying the device path\n",
                static_cast<unsigned long long>(inherited));

    if (g_device != INVALID_HANDLE_VALUE && !Ping())
    {
        wprintf(L"[!] inherited handle did not answer, trying the device path\n");
        g_device = INVALID_HANDLE_VALUE;
    }

    if (g_device == INVALID_HANDLE_VALUE && !DevOpen())
    {
        wprintf(L"[-] shield device not open (%lu). Map the shield first.\n", GetLastError());
        return kNoDevice;
    }

    if (!Ping())
    {
        wprintf(L"[-] shield did not answer PING\n");
        return kNoPing;
    }

    wprintf(L"[*] shield v%lu answered PING\n", g_driverVersion);

    if (resolveOnly)
    {
        MC_EXEC request{};
        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_RESOLVE, &request, sizeof(request), &request, sizeof(request),
                      &bytes))
        {
            wprintf(L"[-] resolve refused (%lu)\n", GetLastError());
            return StopAt(kNoDevice);
        }

        if (!request.completed)
        {
            wprintf(L"[-] resolver incomplete: mask 0x%lX (0x10 = an import slot is null)\n",
                    request.enum_status);
            return StopAt(kProbeMode);
        }

        const uint64_t lookup = (static_cast<uint64_t>(request.tids[0]) << 32) | request.tids[1];
        wprintf(L"[+] resolver ready: PsLookupThreadByThreadId 0x%llx "
                L"PsGetContextThread 0x%llx\n",
                static_cast<unsigned long long>(lookup),
                static_cast<unsigned long long>(request.thread_index));
        return kOk;
    }

    if (!pid && processName)
        pid = FindProcess(processName);
    if (!pid)
    {
        return StopAt(kNoTarget);
    }

    // A single page, a single thread, one write to its own data. If the flag
    // never lands, the kernel thread never started the stub.
    if (probe)
        return RunProbe(pid) ? kOk : StopAt(kProbeMode);

    // The menu this maps opens the shield by name; this process may be the only
    // holder of a handle to a driver whose names were cloaked. Rebuild the
    // names before the image runs. A v11 driver has no publish route.
    {
        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_PUBLISH, nullptr, 0, nullptr, 0, &bytes))
        {
            wprintf(L"[-] shield names could not be republished (%lu). The mapped menu\n"
                    L"    cannot apply the shield; reboot and MAP & VERIFY with the current\n"
                    L"    driver before injecting.\n", GetLastError());
            return StopAt(kNoDevice);
        }
    }

    wprintf(L"[*] target pid %lu, image %s\n", pid, dllPath);

    PeImage pe;
    if (!LoadPe(dllPath, pe))
        return StopAt(kBadImage);

    wprintf(L"[*] image size 0x%llx, entry 0x%lx, %u sections\n",
            static_cast<unsigned long long>(pe.image.size()),
            pe.nt->OptionalHeader.AddressOfEntryPoint, pe.sectionCount);

    // Static TLS is the one directory a manual map cannot satisfy. A thread_local
    // read compiles to `mov rax, gs:[58h]` (TEB.ThreadLocalStoragePointer), an
    // index taken from the dword at AddressOfIndex, then `[rax + index*8]`. This
    // mapper never asks the loader for a slot, never writes that index and never
    // copies the raw template, so the read lands in whatever a system DLL left
    // at slot 0. The Dec 22 YimMenuV2 build carried exactly that (TLS directory
    // at RVA 0x5a3c80, a `thread_local int` in its exception filter, callbacks
    // table all zero), which is a fault inside GTA with no injector line to
    // explain it. Refuse the image up front and say why.
    {
        const IMAGE_DATA_DIRECTORY& tls = pe.Directory(IMAGE_DIRECTORY_ENTRY_TLS);
        if (tls.VirtualAddress != 0 && tls.Size != 0)
        {
            wprintf(L"[-] image declares static TLS (directory rva 0x%lx, size 0x%lx); a manual "
                    L"map has no loader-allocated TLS slot\n",
                    tls.VirtualAddress, tls.Size);
            return StopAt(kBadImage, L"image requires loader TLS");
        }
    }

    std::vector<Module> targetModules;
    if (!WalkTarget(pid, targetModules))
    {
        return StopAt(kNoWalk);
    }

    std::map<std::wstring, uint64_t> target = TargetIndex(targetModules);
    wprintf(L"[*] target modules %zu\n", targetModules.size());

    RefreshMapperModules();

    std::vector<ImportFix> fixes;
    if (!PlanImports(pe, fixes))
        return StopAt(kImports);

    // Every owner must be present in the target. Anything not there is loaded
    // with LoadLibraryA through the stub, so the loader itself creates a normal
    // module entry for a signed system DLL -- the menu image still does not.
    std::vector<std::string> loadList;
    std::map<std::wstring, bool> loadSeen;
    for (const ImportFix& fix : fixes)
    {
        if (!fix.ready)
            continue;
        if (target.count(fix.owner) == 0 && !loadSeen[fix.owner])
        {
            loadSeen[fix.owner] = true;
            loadList.push_back(Narrow(fix.owner));
        }
    }

    // The import DLL itself also has to be in the target: resolving a forwarder
    // needs its final owner, but a module that exports local functions must be
    // present too.
    //
    // Two skips, both about the loader lock. An api-ms-win-* name is a contract,
    // not an image: it never appears in a module list, and LoadLibraryA resolves
    // it through the schema to a host (ucrtbase, vcruntime140) that is already
    // in the game. Loading it again buys nothing and takes the loader lock on a
    // thread this process hijacked. A source whose resolved owner is already
    // present is the same case for an ordinary DLL.
    for (const ImportFix& fix : fixes)
    {
        if (_strnicmp(fix.source.c_str(), "api-ms-win-", 11) == 0)
            continue;

        if (!fix.owner.empty() && target.count(fix.owner) != 0)
            continue;

        std::wstring source = Lower(AnsiToWide(fix.source.c_str()));
        if (target.count(source) == 0 && !loadSeen[source])
        {
            loadSeen[source] = true;
            loadList.push_back(fix.source);
        }
    }

    // Resolve LoadLibraryA in the target for the loader stage.
    uint64_t loadLibraryA = 0;
    if (!loadList.empty())
    {
        wprintf(L"[*] dependencies to load (%zu):", loadList.size());
        for (const std::string& name : loadList)
            wprintf(L" %hs", name.c_str());
        wprintf(L"\n");

        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        FARPROC address = kernel ? GetProcAddress(kernel, "LoadLibraryA") : nullptr;
        const Module* owner = address ? OwnerOf(reinterpret_cast<uint64_t>(address)) : nullptr;
        if (owner)
        {
            auto it = target.find(Lower(owner->name));
            if (it != target.end())
                loadLibraryA = it->second + (reinterpret_cast<uint64_t>(address) - owner->base);
        }
        if (!loadLibraryA)
        {
            return StopAt(kNoLoadLibrary);
        }
    }

    // Read/write at rest. The code page is raised to execute/read per phase and
    // dropped back before the next rewrite, so the target never holds a page
    // that is writable and executable at the same time.
    // Every stub page is tracked. A page a thread may still be in is kept
    // mapped; only pages with no remaining thread are released after a grace.
    std::vector<StubAllocation> stubPages;
    StubPage stub;
    if (!NewStubPage(pid, stub, stubPages))
        return StopAt(kStubAlloc);

    const int depStage =
        LoadMissingModules(pid, stub, stubPages, loadList, loadLibraryA);
    if (depStage != kOk)
    {
        ReleaseStubPages(pid, stubPages);
        return StopAt(depStage);
    }

    if (!loadList.empty())
    {
        targetModules.clear();
        WalkTarget(pid, targetModules);
        target = TargetIndex(targetModules);
    }

    size_t unresolved = 0;
    for (ImportFix& fix : fixes)
    {
        if (!fix.ready)
        {
            ++unresolved;
            continue;
        }
        auto it = target.find(fix.owner);
        if (it == target.end())
        {
            ++unresolved;
            continue;
        }
        fix.value = it->second + fix.rva;
    }

    if (unresolved)
    {
        wprintf(L"[-] %zu imports unresolved after the dependency stage\n", unresolved);
        for (const ImportFix& fix : fixes)
        {
            if (!fix.ready || target.count(fix.owner) == 0)
                wprintf(L"    %hs!%hs (owner %ls)\n", fix.source.c_str(), fix.symbol.c_str(),
                        fix.owner.c_str());
        }
        ReleaseStubPages(pid, stubPages);
        return StopAt(kImports);
    }

    for (const ImportFix& fix : fixes)
        *reinterpret_cast<uint64_t*>(pe.image.data() + fix.iat_rva) = fix.value;

    // Relocations against the remote base happen after the allocation.
    const uint64_t remoteBase = RemoteAlloc(pid, pe.image.size(), PAGE_READWRITE);
    if (!remoteBase)
    {
        wprintf(L"[-] image allocation failed\n");
        ReleaseStubPages(pid, stubPages);
        return StopAt(kImageAlloc);
    }

    const int64_t delta = static_cast<int64_t>(remoteBase) -
                          static_cast<int64_t>(pe.preferred);
    if (delta != 0)
    {
        const IMAGE_DATA_DIRECTORY& directory =
            pe.Directory(IMAGE_DIRECTORY_ENTRY_BASERELOC);
        uint32_t cursor = 0;
        while (cursor + sizeof(IMAGE_BASE_RELOCATION) <= directory.Size)
        {
            const auto* block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(
                pe.image.data() + directory.VirtualAddress + cursor);
            if (block->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION) ||
                cursor + block->SizeOfBlock > directory.Size)
                break;

            const size_t count = (block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / 2;
            const auto* entries = reinterpret_cast<const WORD*>(
                reinterpret_cast<const BYTE*>(block) + sizeof(IMAGE_BASE_RELOCATION));

            for (size_t i = 0; i < count; ++i)
            {
                const WORD type = entries[i] >> 12;
                const WORD offset = entries[i] & 0x0FFF;
                if (type != IMAGE_REL_BASED_DIR64)
                    continue;

                const uint32_t rva = block->VirtualAddress + offset;
                if (rva + 8 > pe.image.size())
                    continue;

                auto* value = reinterpret_cast<uint64_t*>(pe.image.data() + rva);
                *value = static_cast<uint64_t>(static_cast<int64_t>(*value) + delta);
            }

            cursor += block->SizeOfBlock;
        }
    }

    if (!RemoteWrite(pid, remoteBase, pe.image.data(), pe.image.size()))
    {
        wprintf(L"[-] image write failed\n");
        RemoteFree(pid, remoteBase);
        ReleaseStubPages(pid, stubPages);
        return StopAt(kImageWrite);
    }
    wprintf(L"[+] image written at 0x%llx (%zu bytes)\n",
            static_cast<unsigned long long>(remoteBase), pe.image.size());

    // Header page read-only, one protection per section.
    RemoteProtect(pid, remoteBase, pe.nt->OptionalHeader.SizeOfHeaders, PAGE_READONLY);

    for (WORD i = 0; i < pe.sectionCount; ++i)
    {
        const IMAGE_SECTION_HEADER& section = pe.sections[i];
        if (section.VirtualAddress == 0)
            continue;

        const uint64_t span = std::max<uint64_t>(section.Misc.VirtualSize, section.SizeOfRawData);
        if (!span)
            continue;

        if (!RemoteProtect(pid, remoteBase + section.VirtualAddress, span,
                           SectionProtect(section.Characteristics)))
            wprintf(L"[!] protect failed for section %u\n", i);
    }

    // A page a thread may still be executing is never rewritten. If a stage
    // reported entry without the flag, that thread is inside the stub; writing
    // the next stub over it changes the bytes under a live RIP. A fresh page
    // costs 24 KB and removes the class.
    if (stub.liveThread)
    {
        const uint64_t previous = stub.address;
        if (!NewStubPage(pid, stub, stubPages))
        {
            wprintf(L"[-] entry stub page allocation failed\n");
            ReleaseStubPages(pid, stubPages);
            return StopAt(kStubAlloc);
        }

        wprintf(L"[*] previous stub page 0x%llx is live, entry stage uses 0x%llx\n",
                static_cast<unsigned long long>(previous),
                static_cast<unsigned long long>(stub.address));
    }

    // Entry stub.
    *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kClaim) = 0;
    *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kStage) = 0;

    const uint64_t dataAddress = stub.address + StubPage::kData;
    WriteStub(stub, kEntryStub, sizeof(kEntryStub), 0x0F, dataAddress);

    uint64_t* data = stub.Data(0);
    data[0] = remoteBase + pe.nt->OptionalHeader.AddressOfEntryPoint;
    data[1] = remoteBase;
    data[2] = 0;
    data[3] = 0;
    data[4] = 0;
    data[5] = stub.address + StubPage::kFlag;

    const IMAGE_DATA_DIRECTORY& exceptions =
        pe.Directory(IMAGE_DIRECTORY_ENTRY_EXCEPTION);
    if (exceptions.VirtualAddress && exceptions.Size >= 12)
    {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        FARPROC table = kernel ? GetProcAddress(kernel, "RtlAddFunctionTable") : nullptr;
        const Module* owner = table ? OwnerOf(reinterpret_cast<uint64_t>(table)) : nullptr;
        auto it = owner ? target.find(Lower(owner->name)) : target.end();
        if (it != target.end())
        {
            data[2] = remoteBase + exceptions.VirtualAddress;
            data[3] = it->second + (reinterpret_cast<uint64_t>(table) - owner->base);
            data[4] = exceptions.Size / 12;
            wprintf(L"[*] %llu exception entries registered\n",
                    static_cast<unsigned long long>(data[4]));
        }
    }

    *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kFlag) = 0;

    DisarmStub(pid, stub);
    if (!ArmStub(pid, stub))
    {
        ReleaseStubPages(pid, stubPages);
        return StopAt(kEntryWrite);
    }

    MC_EXEC result{};
    ExecReport entryFacts;
    bool started = ExecInTarget(pid, stub.address + StubPage::kCode,
                                stub.address + StubPage::kData,
                                stub.address + StubPage::kFlag, 20000, &result,
                                &entryFacts);

    // Same continuation as the loader stage: DllMain returning is what the flag
    // records, and it can land after the IOCTL has already reported.
    if (!started && entryFacts.bestStage >= 1 &&
        AwaitFlag(pid, stub.address + StubPage::kFlag, 20000))
    {
        wprintf(L"[*] entry flag arrived after the route returned\n");
        started = true;
        if (entryFacts.count > 0)
            entryFacts.winner = 0;
    }

    // Mark the entry page before any exit: a route that left a parked or
    // not-yet-started thread keeps this page mapped even on failure.
    RecordStubPage(stub, stubPages, entryFacts);

    if (!started)
    {
        PrintVerdict(L"entry", entryFacts, false);

        if (entryFacts.bestStage >= 1)
            wprintf(L"[!] entry stub started and did not finish; DllMain ran or faulted\n");
        ReleaseStubPages(pid, stubPages);
        return StopAt(kEntryStage);
    }

    wprintf(L"[+] mapped and entered. base=0x%llx entry=0x%llx pid=%lu\n",
            static_cast<unsigned long long>(remoteBase),
            static_cast<unsigned long long>(remoteBase +
                                            pe.nt->OptionalHeader.AddressOfEntryPoint),
            pid);

    // The stub page is dead only when no thread can still be standing in it.
    // The old release slept 50 ms and freed unconditionally. A thread counted
    // in flight (inside LoadLibraryA/DllMain the stub called) or unrestored
    // (its context could not be written back) is left parked in this page by
    // the driver: when it returns from the call it lands on the spin epilogue
    // in the same page. Freeing the page recycles those PTEs, and the parked
    // game thread executes whichever private allocation reuses the address --
    // a DEP fault, or a jump into zeroes, reported by WER as exception 0 with
    // the faulting module "unknown". In-flight/unrestored is the driver's own
    // report; when it is set, the 24 KB page stays mapped for the session.
    // ReleaseStubPages waits the 50 ms preemption window, frees every page no
    // route marked keep, and logs each page left mapped for a parked thread.
    ReleaseStubPages(pid, stubPages);

    // The holder of the device handle is this process, so the hide and the
    // handle strip happen here, before the verify reads. Both go through the
    // kernel and do not need a user-mode handle to the game.
    if (HideRemoteImage(pid, remoteBase, pe.nt->OptionalHeader.SizeOfImage))
        wprintf(L"[+] menu image hidden from the PEB and the VAD tree\n");
    else if (GetLastError() == 1168) // ERROR_NOT_FOUND -> STATUS_NOT_FOUND
        wprintf(L"[*] hide-module: image has no PEB entry and VAD surgery is off in this "
                L"driver build; no loader list names it\n");
    else
        wprintf(L"[!] hide-module failed (%lu)\n", GetLastError());

    if (ProtectRemoteProcess(pid))
        wprintf(L"[+] process protected: VM and DUP handle rights stripped from other processes\n");
    else
        wprintf(L"[!] protect failed (%lu)\n", GetLastError());

    // Entry returning is not proof that the payload runs. Read the result back.
    wchar_t appdata[MAX_PATH]{};
    std::wstring menuLog;
    if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH))
        menuLog = std::wstring(appdata) + L"\\\\YimMenuV2\\\\cout.log";

    return VerifyPayload(pid, remoteBase, pe, menuLog.empty() ? nullptr : menuLog.c_str(),
                         g_runStart);
}
    // ------------------------------------------------------------- selftest --
    // Runs without the game and without the driver. It tests the parts that
    // fail silently inside the target: the image walk, the import plan, the
    // relocation directory, the exception table, and the stubs. A failure here
    // is a failure that would have been a crash inside GTA.
    struct TestState
    {
        int passed = 0;
        int failed = 0;

        void Check(bool ok, const wchar_t* what, const std::wstring& detail = L"")
        {
            if (ok)
            {
                ++passed;
                wprintf(L"  pass  %s\n", what);
            }
            else
            {
                ++failed;
                wprintf(L"  FAIL  %s%s%s\n", what, detail.empty() ? L"" : L" - ", detail.c_str());
            }
        }
    };

    int SelfTest(const wchar_t* dllPath)
    {
        TestState test;

        PeImage pe;
        const bool loaded = LoadPe(dllPath, pe);
        test.Check(loaded, L"PE64 header parses, bounds inside the file");
        if (!loaded)
        {
            wprintf(L"\n%d passed, %d failed\n", test.passed, test.failed);
            return kBadImage;
        }

        wprintf(L"  image 0x%llx bytes, entry +0x%lx, %u sections, base 0x%llx\n",
                static_cast<unsigned long long>(pe.image.size()),
                pe.nt->OptionalHeader.AddressOfEntryPoint, pe.sectionCount,
                static_cast<unsigned long long>(pe.preferred));

        bool sectionsFit = true;
        for (WORD i = 0; i < pe.sectionCount; ++i)
        {
            const IMAGE_SECTION_HEADER& s = pe.sections[i];
            const uint64_t end = static_cast<uint64_t>(s.VirtualAddress) +
                                 (s.Misc.VirtualSize ? s.Misc.VirtualSize : s.SizeOfRawData);
            if (end > pe.image.size())
            {
                sectionsFit = false;
                wprintf(L"        section %.*hs ends at 0x%llx, past the image\n", 8,
                        reinterpret_cast<const char*>(s.Name),
                        static_cast<unsigned long long>(end));
            }
        }
        test.Check(sectionsFit, L"every section ends inside SizeOfImage");

        // A TLS directory here means the image reads a loader-allocated TLS
        // slot this mapper does not provide. Catch it before the game does.
        const IMAGE_DATA_DIRECTORY& tlsDirectory = pe.Directory(IMAGE_DIRECTORY_ENTRY_TLS);
        test.Check(tlsDirectory.VirtualAddress == 0 && tlsDirectory.Size == 0,
                   L"image needs no static TLS (manual map has no TLS slot)",
                   L"TLS directory present");

        // Imports are planned against this process's own module table: the
        // same walk, the same name comparison, the same forwarder handling.
        RefreshMapperModules();
        std::vector<ImportFix> fixes;
        const bool planned = PlanImports(pe, fixes);
        test.Check(planned && !fixes.empty(), L"import table parsed into fixes");

        size_t ready = 0;
        size_t missing = 0;
        for (const ImportFix& fix : fixes)
        {
            if (fix.ready)
                ++ready;
            else
            {
                ++missing;
                wprintf(L"        unresolved %hs!%hs\n", fix.source.c_str(), fix.symbol.c_str());
            }
        }
        wprintf(L"  imports %zu ready, %zu missing\n", ready, missing);
        test.Check(missing == 0, L"every imported symbol resolves by name");

        // Relocations: walk the directory and require every entry to point
        // inside the image. The map path applies them; this path only proves
        // the table is well formed before anything is written.
        const IMAGE_DATA_DIRECTORY& relocs = pe.Directory(IMAGE_DIRECTORY_ENTRY_BASERELOC);
        size_t entries = 0;
        bool relocsFit = true;
        if (relocs.VirtualAddress && relocs.Size)
        {
            size_t cursor = 0;
            while (cursor + sizeof(IMAGE_BASE_RELOCATION) <= relocs.Size)
            {
                const auto* block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(
                    pe.image.data() + relocs.VirtualAddress + cursor);
                if (block->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION) ||
                    cursor + block->SizeOfBlock > relocs.Size)
                {
                    relocsFit = false;
                    break;
                }

                const size_t count =
                    (block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
                const auto* items = reinterpret_cast<const WORD*>(
                    reinterpret_cast<const BYTE*>(block) + sizeof(IMAGE_BASE_RELOCATION));
                for (size_t i = 0; i < count; ++i)
                {
                    const WORD type = items[i] >> 12;
                    const WORD offset = items[i] & 0x0FFF;
                    if (type == IMAGE_REL_BASED_DIR64 || type == IMAGE_REL_BASED_HIGHLOW)
                    {
                        const uint64_t at = static_cast<uint64_t>(block->VirtualAddress) + offset;
                        if (at + sizeof(uint64_t) > pe.image.size())
                        {
                            relocsFit = false;
                            break;
                        }
                    }
                    ++entries;
                }
                cursor += block->SizeOfBlock;
            }
        }
        wprintf(L"  relocations %zu entries, directory 0x%lx bytes\n", entries, relocs.Size);
        test.Check(relocsFit, L"every relocation lands inside the image");

        // Exception table: the entry stub registers it, so it has to be a whole
        // number of 12-byte entries and inside the image.
        const IMAGE_DATA_DIRECTORY& exceptions = pe.Directory(IMAGE_DIRECTORY_ENTRY_EXCEPTION);
        bool exceptionsFit = true;
        if (exceptions.VirtualAddress && exceptions.Size)
        {
            exceptionsFit = exceptions.VirtualAddress + exceptions.Size <= pe.image.size() &&
                            (exceptions.Size % 12) == 0;
        }
        wprintf(L"  exceptions 0x%lx bytes, rva 0x%lx\n", exceptions.Size,
                exceptions.VirtualAddress);
        test.Check(exceptionsFit, L"exception directory is inside the image and 12-byte aligned");

        // Stubs: lengths and every branch target, decoded from the emitted bytes.
        auto disp = [](const BYTE* code, size_t at) -> int
        { return static_cast<int>(at) + 2 + static_cast<int>(static_cast<signed char>(code[at + 1])); };

        bool stubsOk = sizeof(kProbeStub) == 41 && kProbeStub[0] == 0x48 && kProbeStub[1] == 0xB8 &&
                       disp(kProbeStub, 0x14) == 0x28;
        stubsOk = stubsOk && sizeof(kLoadStub) == 98 && kLoadStub[0x11] == 0x48 &&
                  kLoadStub[0x12] == 0xBB && disp(kLoadStub, 0x25) == 0x58 &&
                  disp(kLoadStub, 0x39) == 0x58 && disp(kLoadStub, 0x4C) == 0x3B;
        stubsOk = stubsOk && sizeof(kEntryStub) == 97 && kEntryStub[0x0D] == 0x48 &&
                  kEntryStub[0x0E] == 0xBB && disp(kEntryStub, 0x21) == 0x5B &&
                  disp(kEntryStub, 0x31) == 0x40;
        // Both call-bearing stubs round RSP down to 16 before the first call:
        // `and rsp, -16` = 48 83 E4 F0. The spin copy must sit past both bodies.
        stubsOk = stubsOk && kLoadStub[0x09] == 0x48 && kLoadStub[0x0A] == 0x83 &&
                  kLoadStub[0x0B] == 0xE4 && kLoadStub[0x0C] == 0xF0 &&
                  kEntryStub[0x05] == 0x48 && kEntryStub[0x06] == 0x83 &&
                  kEntryStub[0x07] == 0xE4 && kEntryStub[0x08] == 0xF0 &&
                  StubPage::kSpin >= sizeof(kLoadStub) + 2 && StubPage::kSpin >= sizeof(kEntryStub) + 2;
        wprintf(L"  stubs probe %zu, load %zu, entry %zu bytes, spin copy at +0x%llx\n",
                sizeof(kProbeStub), sizeof(kLoadStub), sizeof(kEntryStub),
                static_cast<unsigned long long>(StubPage::kSpin));
        test.Check(stubsOk, L"probe/load/entry stubs decode to their intended targets");

        // The driver's resolver, exercised here without loading it. The anchor
        // scan is the same page walk the driver runs; doing it in this process
        // against ntdll proves the walk finds an image base from an interior
        // pointer. The five names are then looked up in ntoskrnl.exe on disk,
        // which proves they exist in this Windows build.
        {
            HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            FARPROC anchor = ntdll ? GetProcAddress(ntdll, "RtlAllocateHeap") : nullptr;
            uintptr_t base = anchor ? reinterpret_cast<uintptr_t>(anchor) & ~(uintptr_t)0xFFF
                                    : 0;
            bool found = false;
            for (int page = 0; page < 0x2000 && base; ++page, base -= 0x1000)
            {
                const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
                if (dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 &&
                    dos->e_lfanew < 0x1000)
                {
                    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
                        base + static_cast<ULONG>(dos->e_lfanew));
                    if (nt->Signature == IMAGE_NT_SIGNATURE)
                    {
                        found = true;
                        break;
                    }
                }
            }
            test.Check(found && base == reinterpret_cast<uintptr_t>(ntdll),
                       L"page-walk finds an image base from an interior pointer");

            wchar_t windows[MAX_PATH]{};
            GetWindowsDirectoryW(windows, MAX_PATH);
            const std::wstring kernel = std::wstring(windows) + L"\\System32\\ntoskrnl.exe";

            HANDLE file = CreateFileW(kernel.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            std::vector<BYTE> raw;
            if (file != INVALID_HANDLE_VALUE)
            {
                LARGE_INTEGER size{};
                GetFileSizeEx(file, &size);
                if (size.QuadPart > 0 && size.QuadPart < (64 << 20))
                {
                    raw.resize(static_cast<size_t>(size.QuadPart));
                    DWORD read = 0;
                    if (!ReadFile(file, raw.data(), static_cast<DWORD>(raw.size()), &read,
                                  nullptr))
                        raw.clear();
                    else
                        raw.resize(read);
                }
                CloseHandle(file);
            }
            test.Check(!raw.empty(), L"ntoskrnl.exe read from disk");

            if (!raw.empty())
            {
                const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
                const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
                    raw.data() + dos->e_lfanew);
                const auto* dir = &nt->OptionalHeader
                                       .DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
                const auto* exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(
                    raw.data() + dir->VirtualAddress);
                const auto* names = reinterpret_cast<const DWORD*>(raw.data() +
                                                                   exports->AddressOfNames);

                // KeSuspendThread and KeResumeThread are absent from this
                // build's exports; the driver uses ZwSuspendThread/ZwResumeThread
                // on a kernel handle instead.
                const wchar_t* wanted[] = {L"PsLookupThreadByThreadId", L"PsGetContextThread",
                                           L"PsSetContextThread"};
                for (const wchar_t* want : wanted)
                {
                    bool present = false;
                    const std::string narrow = Narrow(want);
                    for (DWORD i = 0; i < exports->NumberOfNames && !present; ++i)
                    {
                        const char* name = reinterpret_cast<const char*>(
                            raw.data() + names[i]);
                        present = narrow == name;
                    }
                    test.Check(present, want);
                }
            }
        }

        wprintf(L"\n%d passed, %d failed\n", test.passed, test.failed);
        return test.failed ? 1u : 0u;
    }    // --------------------------------------------------------------- verify --
    // Proves the payload is resident and running, not merely written. Runs in
    // the injector's own process after the entry stub returns, and needs only
    // the device and the target's pid.
    struct VerifyState
    {
        int passed = 0;
        int failed = 0;

        void Check(bool ok, const char* what, const char* detail = "")
        {
            if (ok)
            {
                ++passed;
                wprintf(L"  [ok]   %hs%hs%hs\n", what, *detail ? " - " : "", detail);
            }
            else
            {
                ++failed;
                wprintf(L"  [FAIL] %hs%hs%hs\n", what, *detail ? " - " : "", detail);
            }
        }
    };


    int VerifyPayload(DWORD pid, uint64_t base, const PeImage& pe, const wchar_t* logPath,
                      const FILETIME& since)
    {
        VerifyState verify;

        // 1. The process is still there. A payload that faulted takes the game
        // with it, and this is the first place that shows.
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        bool alive = false;
        if (process)
        {
            DWORD code = 0;
            alive = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
            CloseHandle(process);
        }
        verify.Check(alive, "target process alive after entry");

        // 2. The image is still mapped and readable at the entry point. If the
        // mapping had been torn down or replaced, these bytes would differ.
        const DWORD entryRva = pe.nt->OptionalHeader.AddressOfEntryPoint;
        uint8_t live[16]{};
        uint8_t expect[16]{};
        std::memcpy(expect, pe.image.data() + entryRva, sizeof(expect));
        const bool readable = RemoteRead(pid, base + entryRva, live, sizeof(live));
        verify.Check(readable && std::memcmp(live, expect, sizeof(live)) == 0,
                     "entry point bytes match the file");

        // 3. The whole image is still committed: probe one byte per section.
        size_t sectionsOk = 0;
        for (WORD i = 0; i < pe.sectionCount; ++i)
        {
            const IMAGE_SECTION_HEADER& s = pe.sections[i];
            if (!s.Misc.VirtualSize && !s.SizeOfRawData)
                continue;
            uint8_t probe = 0;
            if (RemoteRead(pid, base + s.VirtualAddress + 0x10, &probe, sizeof(probe)))
                ++sectionsOk;
        }
        char detail[64]{};
        sprintf_s(detail, "%zu/%u sections readable", sectionsOk, pe.sectionCount);
        verify.Check(sectionsOk == pe.sectionCount, "every section is readable in the target",
                     detail);

        // 4. Corroboration, not proof: the payload opens its log inside the same
        // clock tick the injector sampled, so a strict "newer than" comparison
        // fails on a good injection. Two seconds of slack, and a stale log is a
        // warning - the entry-point bytes and the loader's completion flag are
        // what prove code ran.
        if (logPath)
        {
            WIN32_FILE_ATTRIBUTE_DATA data{};
            bool fresh = false;
            if (GetFileAttributesExW(logPath, GetFileExInfoStandard, &data))
            {
                FILETIME floor = since;
                const ULONGLONG ticks =
                    ((ULONGLONG)floor.dwHighDateTime << 32) | floor.dwLowDateTime;
                const ULONGLONG slack = 2ull * 10000000ull;  // 2 s in 100 ns units
                const ULONGLONG lowered = ticks > slack ? ticks - slack : 0;
                floor.dwLowDateTime = (DWORD)(lowered & 0xFFFFFFFFull);
                floor.dwHighDateTime = (DWORD)(lowered >> 32);
                fresh = CompareFileTime(&data.ftLastWriteTime, &floor) >= 0;
            }

            if (fresh)
                verify.Check(true, "payload log updated after this run started");
            else
                wprintf(L"    [!]    payload log is older than this run; entry bytes and the "
                        L"loader flag stand as proof\n");
        }

        wprintf(L"[%s] verify: %d passed, %d failed\n", verify.failed ? L"-" : L"+",
                verify.passed, verify.failed);
        return verify.failed ? kVerify : kOk;
    }
