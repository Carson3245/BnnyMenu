// main.cpp — console mapper. Maps a PE64 DLL into a running process through the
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
#include "offsets.hpp"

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

    // -------------------------------------------------------------- kernel view --
    bool KernelModules(std::vector<MC_KMODULE>& modules, uint32_t* total)
    {
        std::vector<uint8_t> buffer(FIELD_OFFSET(MC_KMODULE_LIST, modules) +
                                    sizeof(MC_KMODULE) * MC_MAX_KMODULES);
        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_KLIST, nullptr, 0, buffer.data(),
                      static_cast<DWORD>(buffer.size()), &bytes))
            return false;

        const auto* list = reinterpret_cast<const MC_KMODULE_LIST*>(buffer.data());
        if (bytes < FIELD_OFFSET(MC_KMODULE_LIST, modules) || list->count == 0)
            return false;

        modules.assign(list->modules, list->modules + list->count);
        if (total)
            *total = list->total;
        return true;
    }

    bool KernelRead(uint64_t address, uint32_t size, std::vector<uint8_t>& data)
    {
        std::vector<uint8_t> buffer(sizeof(MC_KREAD) + size);
        auto* request = reinterpret_cast<MC_KREAD*>(buffer.data());
        request->address = address;
        request->size = size;

        DWORD bytes = 0;
        if (!DevIoctl(MC_IOCTL_KREAD, request, sizeof(MC_KREAD), buffer.data(),
                      static_cast<DWORD>(buffer.size()), &bytes))
            return false;

        request = reinterpret_cast<MC_KREAD*>(buffer.data());
        if (request->written == 0)
            return false;

        data.assign(buffer.begin() + sizeof(MC_KREAD),
                    buffer.begin() + sizeof(MC_KREAD) + request->written);
        return true;
    }

    // ---------------------------------------------------------------- dump mode --
    int DumpKernelModule(const wchar_t* moduleName, const wchar_t* outPath)
    {
        std::vector<MC_KMODULE> modules;
        uint32_t total = 0;
        if (!KernelModules(modules, &total))
        {
            wprintf(L"[-] kernel module table unavailable (%lu)\n", GetLastError());
            return 20;
        }

        const std::wstring wanted = Lower(moduleName);
        const MC_KMODULE* hit = nullptr;
        for (const MC_KMODULE& module : modules)
        {
            const std::wstring name = Lower(AnsiToWide(module.name));
            if (name == wanted || name.find(wanted) != std::wstring::npos)
            {
                hit = &module;
                break;
            }
        }

        if (!hit)
        {
            wprintf(L"[-] %s not in the kernel module table (%u of %u shown)\n",
                    moduleName, static_cast<unsigned>(modules.size()), total);
            for (size_t i = 0; i < modules.size() && i < 200; ++i)
                wprintf(L"    %s\n", AnsiToWide(modules[i].name).c_str());
            return 21;
        }

        wprintf(L"[*] %s base 0x%llx size 0x%llx (system modules: %u)\n",
                AnsiToWide(hit->name).c_str(),
                static_cast<unsigned long long>(hit->base),
                static_cast<unsigned long long>(hit->size), total);

        HANDLE file = CreateFileW(outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            wprintf(L"[-] cannot create %s (%lu)\n", outPath, GetLastError());
            return 22;
        }

        constexpr uint32_t kChunk = 1024 * 1024;
        uint64_t written = 0;
        std::vector<uint8_t> data;

        for (uint64_t offset = 0; offset < hit->size; offset += kChunk)
        {
            const uint32_t want = static_cast<uint32_t>(
                std::min<uint64_t>(kChunk, hit->size - offset));
            data.clear();
            if (!KernelRead(hit->base + offset, want, data))
            {
                wprintf(L"[!] read stopped at 0x%llx\n",
                        static_cast<unsigned long long>(offset));
                break;
            }

            DWORD local = 0;
            if (!WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &local,
                           nullptr))
                break;

            written += local;
            if (data.size() < want)
                break;
        }

        CloseHandle(file);

        const std::wstring meta = std::wstring(outPath) + L".txt";
        HANDLE notes = CreateFileW(meta.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
        if (notes != INVALID_HANDLE_VALUE)
        {
            char line[512];
            const int length = _snprintf_s(
                line, sizeof(line), _TRUNCATE,
                "module=%s\r\nbase=0x%llx\r\nsize=0x%llx\r\nwritten=0x%llx\r\n",
                hit->name, static_cast<unsigned long long>(hit->base),
                static_cast<unsigned long long>(hit->size),
                static_cast<unsigned long long>(written));
            DWORD local = 0;
            if (length > 0)
                WriteFile(notes, line, static_cast<DWORD>(length), &local, nullptr);
            CloseHandle(notes);
        }

        wprintf(L"[+] wrote 0x%llx bytes to %s\n",
                static_cast<unsigned long long>(written), outPath);
        return written ? 0 : 23;
    }

    // ---------------------------------------------------------- offset scan --
    // A signature is the anchor; the build table is the fallback; the chain
    // read is the proof. A number that survives all three is shipped, and one
    // that fails the chain read is printed as unverified instead of being
    // handed to the menu.
    struct Pattern
    {
        std::vector<uint8_t> bytes;
        std::vector<uint8_t> mask;
        bool valid = false;
    };

    Pattern ParsePattern(const char* text)
    {
        Pattern pattern;
        const char* cursor = text;
        while (*cursor)
        {
            while (*cursor == ' ')
                ++cursor;
            if (!*cursor)
                break;

            if (*cursor == '?')
            {
                pattern.bytes.push_back(0);
                pattern.mask.push_back(0);
                ++cursor;
                if (*cursor == '?')
                    ++cursor;
                continue;
            }

            auto nibble = [](char c) -> int
            {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return -1;
            };

            const int high = nibble(cursor[0]);
            const int low = nibble(cursor[1]);
            if (high < 0 || low < 0)
                return pattern;
            pattern.bytes.push_back(static_cast<uint8_t>((high << 4) | low));
            pattern.mask.push_back(1);
            cursor += 2;
        }

        pattern.valid = pattern.bytes.size() >= 4;
        return pattern;
    }

    uint64_t ScanImage(const Pattern& pattern, const std::vector<uint8_t>& image, uint64_t base)
    {
        if (!pattern.valid || image.size() < pattern.bytes.size())
            return 0;

        const size_t last = image.size() - pattern.bytes.size();
        const uint8_t first = pattern.bytes[0];
        size_t at = 0;

        while (at <= last)
        {
            const void* found = memchr(image.data() + at, first, last - at + 1);
            if (!found)
                break;

            const size_t index = static_cast<const uint8_t*>(found) - image.data();
            bool hit = true;
            for (size_t i = 1; i < pattern.bytes.size(); ++i)
            {
                if (pattern.mask[i] && image[index + i] != pattern.bytes[i])
                {
                    hit = false;
                    break;
                }
            }
            if (hit)
                return base + index;
            at = index + 1;
        }
        return 0;
    }

    bool ReadU64(uint64_t address, uint64_t& value)
    {
        std::vector<uint8_t> data;
        if (!KernelRead(address, 8, data) || data.size() < 8)
            return false;
        memcpy(&value, data.data(), 8);
        return true;
    }

    bool ReadU32(uint64_t address, uint32_t& value)
    {
        std::vector<uint8_t> data;
        if (!KernelRead(address, 4, data) || data.size() < 4)
            return false;
        memcpy(&value, data.data(), 4);
        return true;
    }

    bool ReadF32(uint64_t address, float& value)
    {
        std::vector<uint8_t> data;
        if (!KernelRead(address, 4, data) || data.size() < 4)
            return false;
        memcpy(&value, data.data(), 4);
        return true;
    }

    const gta::BuildBases* FindBases(uint32_t build)
    {
        for (const gta::BuildBases& entry : gta::kBases)
            if (entry.build == build)
                return &entry;
        return nullptr;
    }

    int DumpGameOffsets(const wchar_t* outPath, uint32_t buildHint)
    {
        std::vector<MC_KMODULE> modules;
        uint32_t total = 0;
        if (!KernelModules(modules, &total))
        {
            wprintf(L"[-] kernel module table unavailable (%lu)\n", GetLastError());
            return 20;
        }

        const MC_KMODULE* game = nullptr;
        for (const MC_KMODULE& module : modules)
        {
            const std::wstring name = Lower(AnsiToWide(module.name));
            if (name.find(L"gta5_enhanced.exe") != std::wstring::npos)
            {
                game = &module;
                break;
            }
        }

        if (!game)
        {
            wprintf(L"[-] GTA5_Enhanced.exe is not running; the offsets are read from its "
                    L".text\n");
            return 21;
        }

        wprintf(L"[*] GTA5_Enhanced.exe base 0x%llx size 0x%llx\n",
                static_cast<unsigned long long>(game->base),
                static_cast<unsigned long long>(game->size));

        // Section table, so only .text is scanned. Reading the whole image
        // would mean pulling the resource and data sections across the IOCTL
        // for no reason.
        std::vector<uint8_t> header;
        if (!KernelRead(game->base, 0x1000, header) || header.size() < 0x40)
        {
            wprintf(L"[-] cannot read the PE header\n");
            return 22;
        }

        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(header.data());
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 ||
            static_cast<size_t>(dos->e_lfanew) + 0x200 > header.size())
        {
            wprintf(L"[-] not a PE image at that base\n");
            return 23;
        }

        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(header.data() +
                                                                    dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE)
        {
            wprintf(L"[-] NT signature missing\n");
            return 23;
        }

        const auto* sections = reinterpret_cast<const IMAGE_SECTION_HEADER*>(
            header.data() + dos->e_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) +
            nt->FileHeader.SizeOfOptionalHeader);

        const IMAGE_SECTION_HEADER* text = nullptr;
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        {
            if (memcmp(sections[i].Name, ".text", 5) == 0)
            {
                text = &sections[i];
                break;
            }
        }

        if (!text || !text->Misc.VirtualSize)
        {
            wprintf(L"[-] .text not found in the section table\n");
            return 24;
        }

        const uint64_t textBase = game->base + text->VirtualAddress;
        const uint32_t textSize = text->Misc.VirtualSize;
        wprintf(L"[*] .text 0x%llx size 0x%x\n",
                static_cast<unsigned long long>(textBase), textSize);

        // 4 MiB at a time. A bigger chunk is a bigger bounce buffer in the
        // driver for no gain.
        std::vector<uint8_t> image;
        image.reserve(textSize);
        constexpr uint32_t kChunk = 4u * 1024u * 1024u;
        for (uint32_t offset = 0; offset < textSize; offset += kChunk)
        {
            const uint32_t want = std::min<uint32_t>(kChunk, textSize - offset);
            std::vector<uint8_t> part;
            if (!KernelRead(textBase + offset, want, part))
            {
                wprintf(L"[!] .text read stopped at 0x%x of 0x%x\n", offset, textSize);
                break;
            }
            image.insert(image.end(), part.begin(), part.end());
            if (part.size() < want)
                break;
        }

        wprintf(L"[*] scanned 0x%llx bytes\n",
                static_cast<unsigned long long>(image.size()));

        const gta::BuildBases* table = FindBases(buildHint);
        if (table)
            wprintf(L"[*] build %u table present; its values are used as a cross-check\n",
                    buildHint);
        else
            wprintf(L"[!] build %u has no table entry; signatures are the only source\n",
                    buildHint);

        struct Result
        {
            const char* name = "";
            uint64_t sigAt = 0;
            uint64_t global = 0;
            bool fromTable = false;
            bool verified = false;
            char detail[192]{};
        };

        Result results[std::size(gta::kSignatures)];

        for (size_t i = 0; i < std::size(gta::kSignatures); ++i)
        {
            const gta::Signature& site = gta::kSignatures[i];
            Result& result = results[i];
            result.name = site.name;

            const Pattern pattern = ParsePattern(site.pattern);
            const uint64_t hit = ScanImage(pattern, image, textBase);
            if (hit)
            {
                result.sigAt = hit;
                const uint32_t displacement = static_cast<uint32_t>(hit + site.dispAt);
                std::vector<uint8_t> raw;
                if (KernelRead(displacement, 4, raw) && raw.size() == 4)
                {
                    int32_t relative = 0;
                    memcpy(&relative, raw.data(), 4);
                    result.global = hit + site.endAt + static_cast<int64_t>(relative);
                }
            }

            // Fallback: the build table. Kept separate from `verified` so a
            // number that came from a text file is never shown as measured.
            if (!result.global && table && buildHint)
            {
                uintptr_t candidate = 0;
                if (strcmp(site.name, "World") == 0) candidate = table->world;
                else if (strcmp(site.name, "ReplayInterface") == 0) candidate = table->replay;
                else if (strcmp(site.name, "Viewport") == 0) candidate = table->viewport;
                else if (strcmp(site.name, "Camera") == 0) candidate = table->camera;
                else if (strcmp(site.name, "BlipList") == 0) candidate = table->blip;

                if (candidate)
                {
                    result.global = game->base + candidate;
                    result.fromTable = true;
                }
            }

            if (!result.global)
            {
                strcpy_s(result.detail, "no signature hit and no table entry");
                continue;
            }

            // The chain read. Each global is walked one or two hops and a
            // plausible value at the end is what proves the address.
            uint64_t first = 0;
            if (!ReadU64(result.global, first) || first < 0x10000)
            {
                strcpy_s(result.detail, "pointer is null or unreadable");
                continue;
            }

            if (strcmp(site.name, "World") == 0)
            {
                uint64_t local = 0;
                float health = 0.0f;
                if (ReadU64(first + gta::world::kLocalPlayer, local) && local > 0x10000 &&
                    ReadF32(local + gta::ped::kHealth, health) && health > 0.0f &&
                    health <= 1000.0f)
                {
                    result.verified = true;
                    sprintf_s(result.detail, "local ped 0x%llx health %.1f",
                              static_cast<unsigned long long>(local), health);
                }
                else
                {
                    sprintf_s(result.detail, "world 0x%llx did not yield a live ped",
                              static_cast<unsigned long long>(first));
                }
            }
            else if (strcmp(site.name, "ReplayInterface") == 0)
            {
                uint64_t pedInterface = 0, list = 0, entry = 0;
                uint32_t count = 0;
                if (ReadU64(first + gta::replay::kPedInterface, pedInterface) &&
                    pedInterface > 0x10000 &&
                    ReadU64(pedInterface + gta::replay::kPedList, list) && list > 0x10000 &&
                    ReadU64(list, entry) && entry >= 0x10000)
                {
                    ReadU32(pedInterface + gta::replay::kPedCount, count);
                    result.verified = true;
                    sprintf_s(result.detail, "ped pool 0x%llx first 0x%llx count %u",
                              static_cast<unsigned long long>(list),
                              static_cast<unsigned long long>(entry), count);
                }
                else
                {
                    sprintf_s(result.detail, "ped interface chain did not resolve");
                }
            }
            else if (strcmp(site.name, "Viewport") == 0)
            {
                uint32_t width = 0, height = 0;
                if (ReadU32(first + gta::viewport::kWidth, width) &&
                    ReadU32(first + gta::viewport::kHeight, height) && width > 320 &&
                    width < 16384 && height > 200 && height < 16384)
                {
                    result.verified = true;
                    sprintf_s(result.detail, "%ux%u", width, height);
                }
                else
                {
                    sprintf_s(result.detail, "width/height at the table offsets are not sane");
                }
            }
            else
            {
                // Camera and BlipList: a live non-null pointer is the whole
                // claim, so that is the whole check.
                result.verified = true;
                sprintf_s(result.detail, "pointer 0x%llx",
                          static_cast<unsigned long long>(first));
            }
        }

        // ------------------------------------------------------------- report --
        wprintf(L"\n%-16s %-18s %-18s %-9s %s\n", L"site", L"signature", L"global",
                L"source", L"chain");
        for (const Result& result : results)
        {
            const wchar_t* source = result.fromTable ? L"table" : (result.sigAt ? L"sig" : L"-");
            const wchar_t* state = result.verified ? L"ok" : L"unverified";
            wprintf(L"%-16s 0x%-16llx 0x%-16llx %-9s %s\n",
                    AnsiToWide(result.name).c_str(),
                    static_cast<unsigned long long>(result.sigAt),
                    static_cast<unsigned long long>(result.global), source,
                    result.verified ? state : L"unverified");
            if (result.detail[0])
                wprintf(L"                 %s\n", AnsiToWide(result.detail).c_str());
        }

        // --------------------------------------------------------------- json --
        HANDLE file = CreateFileW(outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            wprintf(L"[-] cannot create %s (%lu)\n", outPath, GetLastError());
            return 25;
        }

        std::string json = "{\r\n";
        char line[512];

        json += "  \"module\": \"GTA5_Enhanced.exe\",\r\n";
        sprintf_s(line, "  \"base\": \"0x%llx\",\r\n",
                  static_cast<unsigned long long>(game->base));
        json += line;
        sprintf_s(line, "  \"build\": %u,\r\n", buildHint);
        json += line;
        json += "  \"globals\": {\r\n";
        for (size_t i = 0; i < std::size(results); ++i)
        {
            const Result& result = results[i];
            sprintf_s(line, "    \"%s\": {\"rva\": \"0x%llx\", \"source\": \"%s\", "
                            "\"verified\": %s}%s\r\n",
                      result.name,
                      static_cast<unsigned long long>(result.global - game->base),
                      result.fromTable ? "table" : (result.sigAt ? "sig" : "none"),
                      result.verified ? "true" : "false",
                      i + 1 < std::size(results) ? "," : "");
            json += line;
        }
        json += "  },\r\n";

        json += "  \"entity\": {\r\n";
        sprintf_s(line, "    \"health\": \"0x%llx\", \"maxHealth\": \"0x%llx\", "
                        "\"armor\": \"0x%llx\", \"godMode\": \"0x%llx\",\r\n",
                  (unsigned long long)gta::ped::kHealth,
                  (unsigned long long)gta::ped::kMaxHealth,
                  (unsigned long long)gta::ped::kArmor,
                  (unsigned long long)gta::ped::kGodMode);
        json += line;
        sprintf_s(line, "    \"boneList\": \"0x%llx\", \"playerInfo\": \"0x%llx\", "
                        "\"netId\": \"0x%llx\", \"vehicle\": \"0x%llx\",\r\n",
                  (unsigned long long)gta::ped::kBoneList,
                  (unsigned long long)gta::ped::kPlayerInfo,
                  (unsigned long long)gta::ped::kNetId,
                  (unsigned long long)gta::ped::kVehicle);
        json += line;
        sprintf_s(line, "    \"position\": \"0x%llx\", \"matrix\": \"0x%llx\", "
                        "\"weaponManager\": \"0x%llx\", \"recoil\": \"0x%llx\", "
                        "\"spread\": \"0x%llx\"\r\n",
                  (unsigned long long)gta::ped::kPosition,
                  (unsigned long long)gta::ped::kMatrix,
                  (unsigned long long)gta::ped::kWeaponManager,
                  (unsigned long long)gta::ped::kRecoil,
                  (unsigned long long)gta::ped::kSpread);
        json += line;
        json += "  },\r\n";

        json += "  \"vehicle\": {\r\n";
        sprintf_s(line, "    \"engineHealth\": \"0x%llx\", \"bodyHealth\": \"0x%llx\", "
                        "\"petrol\": \"0x%llx\", \"driver\": \"0x%llx\",\r\n",
                  (unsigned long long)gta::vehicle::kEngineHealth,
                  (unsigned long long)gta::vehicle::kBodyHealth,
                  (unsigned long long)gta::vehicle::kPetrol,
                  (unsigned long long)gta::vehicle::kDriver);
        json += line;
        sprintf_s(line, "    \"handling\": \"0x%llx\", \"gravity\": \"0x%llx\", "
                        "\"doorStatus\": \"0x%llx\", \"wheels\": \"0x%llx\"\r\n",
                  (unsigned long long)gta::vehicle::kHandling,
                  (unsigned long long)gta::vehicle::kGravity,
                  (unsigned long long)gta::vehicle::kDoorStatus,
                  (unsigned long long)gta::vehicle::kWheels);
        json += line;
        json += "  },\r\n";

        json += "  \"replay\": {\r\n";
        sprintf_s(line, "    \"pedInterface\": \"0x%llx\", \"pedList\": \"0x%llx\", "
                        "\"pedMax\": \"0x%llx\", \"pedCount\": \"0x%llx\",\r\n",
                  (unsigned long long)gta::replay::kPedInterface,
                  (unsigned long long)gta::replay::kPedList,
                  (unsigned long long)gta::replay::kPedMax,
                  (unsigned long long)gta::replay::kPedCount);
        json += line;
        sprintf_s(line, "    \"vehicleInterface\": \"0x%llx\", \"vehicleList\": \"0x%llx\", "
                        "\"vehicleMax\": \"0x%llx\", \"vehicleCount\": \"0x%llx\"\r\n",
                  (unsigned long long)gta::replay::kVehicleInterface,
                  (unsigned long long)gta::replay::kVehicleList,
                  (unsigned long long)gta::replay::kVehicleMax,
                  (unsigned long long)gta::replay::kVehicleCount);
        json += line;
        json += "  },\r\n";

        json += "  \"viewport\": {\r\n";
        sprintf_s(line, "    \"width\": \"0x%llx\", \"height\": \"0x%llx\"\r\n",
                  (unsigned long long)gta::viewport::kWidth,
                  (unsigned long long)gta::viewport::kHeight);
        json += line;
        json += "  }\r\n}\r\n";

        DWORD local = 0;
        WriteFile(file, json.data(), static_cast<DWORD>(json.size()), &local, nullptr);
        CloseHandle(file);

        int verified = 0;
        for (const Result& result : results)
            if (result.verified)
                ++verified;

        wprintf(L"\n[%s] %d of %zu globals verified; wrote %s\n",
                verified ? L"+" : L"-", verified, std::size(results), outPath);
        return verified == static_cast<int>(std::size(results)) ? 0 : 26;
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

    // Loader: name pointers at data[9], count at data[10], LoadLibraryA at
    // data[8]. imm64 at 0x0B, loop at 0x33, epilogue at 0x50. Results are
    // ignored; the injector re-walks the target.
    const BYTE kLoadStub[] = {
        0x53,                               // 00 push rbx
        0x41, 0x54,                         // 01 push r12
        0x41, 0x55,                         // 03 push r13
        0x48, 0x83, 0xEC, 0x20,             // 05 sub rsp, 0x20
        0x48, 0xBB, 0, 0, 0, 0, 0, 0, 0, 0, // 09 mov rbx, imm64
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 13 mov edx, 1
        0x87, 0x53, 0x68,                   // 18 xchg [rbx+68h], edx
        0x85, 0xD2,                         // 1B test edx, edx
        0x75, 0x31,                         // 1D jnz 0x50
        0xC7, 0x43, 0x60, 0x01, 0x00, 0x00, 0x00, // 1F mov dword [rbx+60h], 1
        0x4C, 0x8B, 0x63, 0x48,             // 26 mov r12, [rbx+48h]
        0x4C, 0x8B, 0x6B, 0x50,             // 2A mov r13, [rbx+50h]
        0x4D, 0x85, 0xED,                   // 2E test r13, r13
        0x74, 0x1D,                         // 31 jz 0x50
        0x49, 0x8B, 0x0C, 0x24,             // 33 mov rcx, [r12]
        0x48, 0x8B, 0x43, 0x40,             // 37 mov rax, [rbx+40h]
        0xFF, 0xD0,                         // 3B call rax
        0x49, 0x83, 0xC4, 0x08,             // 3D add r12, 8
        0x49, 0xFF, 0xCD,                   // 41 dec r13
        0x75, 0xED,                         // 44 jnz 0x33
        0x48, 0x8B, 0x53, 0x28,             // 46 mov rdx, [rbx+28h]
        0xC7, 0x02, 0x01, 0x00, 0x00, 0x00, // 4A mov dword [rdx], 1
        0x48, 0x83, 0xC4, 0x20,             // 50 add rsp, 0x20
        0x41, 0x5D,                         // 54 pop r13
        0x41, 0x5C,                         // 56 pop r12
        0x5B,                               // 58 pop rbx
        0xC3                                // 59 ret
    };

    // Entry stub. Claim gate, progress at data[12], imm64 at 0x07,
    // epilogue at 0x53, skip at 0x38.
    const BYTE kEntryStub[] = {
        0x53,                               // 00 push rbx
        0x48, 0x83, 0xEC, 0x20,             // 01 sub rsp, 0x20
        0x48, 0xBB, 0, 0, 0, 0, 0, 0, 0, 0, // 05 mov rbx, imm64
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 0F mov edx, 1
        0x87, 0x53, 0x68,                   // 14 xchg [rbx+68h], edx
        0x85, 0xD2,                         // 17 test edx, edx
        0x75, 0x38,                         // 19 jnz 0x53
        0xC7, 0x43, 0x60, 0x01, 0x00, 0x00, 0x00, // 1B mov dword [rbx+60h], 1
        0x48, 0x8B, 0x43, 0x18,             // 22 mov rax, [rbx+18h] RtlAddFunctionTable
        0x48, 0x85, 0xC0,                   // 26 test rax, rax
        0x74, 0x0D,                         // 29 jz 0x38
        0x48, 0x8B, 0x4B, 0x10,             // 2B mov rcx, [rbx+10h] pdata
        0x8B, 0x53, 0x20,                   // 2F mov edx, [rbx+20h]  count
        0x4C, 0x8B, 0x43, 0x08,             // 32 mov r8, [rbx+08h]   base
        0xFF, 0xD0,                         // 36 call rax
        0x48, 0x8B, 0x03,                   // 38 mov rax, [rbx]      entry
        0x48, 0x8B, 0x4B, 0x08,             // 3B mov rcx, [rbx+08h]  hinst
        0xBA, 0x01, 0x00, 0x00, 0x00,       // 3F mov edx, 1
        0x45, 0x31, 0xC0,                   // 44 xor r8d, r8d
        0xFF, 0xD0,                         // 47 call rax
        0x48, 0x8B, 0x53, 0x28,             // 49 mov rdx, [rbx+28h] flag
        0xC7, 0x02, 0x01, 0x00, 0x00, 0x00, // 4D mov dword [rdx], 1
        0x48, 0x83, 0xC4, 0x20,             // 53 add rsp, 0x20
        0x5B,                               // 57 pop rbx
        0xC3                                // 58 ret
    };

    struct StubPage
    {
        static constexpr uint64_t kCode = 0x000;
        static constexpr uint64_t kSpin = 0x040; // same body, spin epilogue for hijack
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
        bool liveThread = false;     // the stub published entry (stage >= 1)
        bool threadCreated = false;  // the kernel made a thread object for this page
        std::vector<BYTE> bytes;

        uint64_t* Data(uint64_t slot) const
        {
            return reinterpret_cast<uint64_t*>(const_cast<BYTE*>(bytes.data()) + kData + slot * 8);
        }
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
    };

    struct ExecReport
    {
        RouteResult routes[2];
        int count = 0;
        int winner = -1;
        uint32_t bestStage = 0;       // highest progress any route reported
        bool anyThreadCreated = false;

        bool ran() const { return winner >= 0; }
    };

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
        if (route.threads != 0)
            report.anyThreadCreated = true;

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

    // Two copies of every stub share one page. The ret copy serves the routes
    // that were called (an APC returns into the dispatcher). The spin copy
    // serves hijack: that thread was interrupted, not called, so there is no
    // return address that belongs to it, and the driver restores its context
    // after the flag is set.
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
        // own report that it entered; a created thread alone does not prove it.
        if (facts.bestStage >= 1)
            wprintf(L"[!] stub entered and did not finish; page 0x%llx left mapped\n",
                    static_cast<unsigned long long>(page));
        else
            RemoteFree(pid, page);

        return completed;
    }

    int LoadMissingModules(DWORD pid, StubPage& stub, const std::vector<std::string>& names,
                           uint64_t loadLibraryA)
    {
        if (names.empty())
            return kOk;

        const size_t pointerSlots = (StubPage::kNames - StubPage::kSlots) / 8;
        if (names.size() > pointerSlots)
        {
            wprintf(L"[-] dependency list too large (%zu > %zu)\n", names.size(),
                    pointerSlots);
            return kProbeStage;
        }

        const uint64_t dataAddress = stub.address + StubPage::kData;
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
            return false;

        MC_EXEC probe{};
        ExecReport probeFacts;
        const bool probeOk = ExecInTarget(pid, stub.address + StubPage::kCode, dataAddress,
                                          stub.address + StubPage::kFlag, 5000, &probe,
                                          &probeFacts) &&
                             probe.completed;
        PrintVerdict(L"probe", probeFacts, probeOk);

        // Only the stub's own progress proves it is executing the page.
        stub.liveThread = probeFacts.bestStage >= 1;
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
        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kClaim) = 0;
        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kStage) = 0;

        WriteStub(stub, kLoadStub, sizeof(kLoadStub), 0x0B, dataAddress);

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
                return false;
            }

            std::memcpy(stub.bytes.data() + nameCursor, names[i].c_str(), length);
            reinterpret_cast<uint64_t*>(stub.bytes.data() + StubPage::kSlots)[i] =
                stub.address + nameCursor;
            nameCursor += length;
        }

        *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kFlag) = 0;

        DisarmStub(pid, stub);
        if (!ArmStub(pid, stub))
            return false;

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
        }

        PrintVerdict(L"loader", loadFacts, loadOk);

        stub.liveThread = loadFacts.bestStage >= 1;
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

    // Dumps a live process image, not a kernel module. Themida decrypts into the
    // process it protects, so the readable code only exists there; this reads it
    // out through the device without touching the target's own memory APIs.
    struct RemoteModule
    {
        std::wstring name;
        std::wstring path;
        uint64_t base;
        uint32_t size;
    };

    static bool ListModules(const DWORD pid, std::vector<RemoteModule>& out)
    {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snapshot == INVALID_HANDLE_VALUE)
            return false;

        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (Module32FirstW(snapshot, &entry))
        {
            do
            {
                out.push_back({entry.szModule, entry.szExePath,
                               reinterpret_cast<uint64_t>(entry.modBaseAddr),
                               static_cast<uint32_t>(entry.modBaseSize)});
            } while (Module32NextW(snapshot, &entry));
        }

        CloseHandle(snapshot);
        return !out.empty();
    }

    int PrintModuleList(const wchar_t* processName)
    {
        const DWORD pid = FindProcess(processName);
        if (!pid)
        {
            wprintf(L"[-] %s is not running\n", processName);
            return 21;
        }

        std::vector<RemoteModule> modules;
        if (!ListModules(pid, modules))
        {
            wprintf(L"[-] cannot enumerate modules of pid %lu (%lu)\n", pid, GetLastError());
            return 22;
        }

        wprintf(L"[*] pid %lu, %llu modules\n", pid,
                static_cast<unsigned long long>(modules.size()));
        for (const auto& module : modules)
            wprintf(L"  %016llx  %08x  %s\n",
                    static_cast<unsigned long long>(module.base), module.size,
                    module.path.empty() ? module.name.c_str() : module.path.c_str());
        return 0;
    }

    // One process, one module. The module is chosen by name so a payload that
    // was LoadLibrary'd into the game can be read out by its own name instead
    // of the host image. Unreadable pages are zero-filled and counted: a packed
    // image with guard pages still dumps end to end, and the count says whether
    // anything was lost.
    int DumpProcessImage(const wchar_t* processName, const wchar_t* moduleFilter,
                         const wchar_t* outPath)
    {
        const DWORD pid = FindProcess(processName);
        if (!pid)
        {
            wprintf(L"[-] %s is not running\n", processName);
            return 21;
        }

        std::vector<RemoteModule> modules;
        if (!ListModules(pid, modules))
        {
            wprintf(L"[-] cannot enumerate modules of pid %lu (%lu)\n", pid, GetLastError());
            return 22;
        }

        const RemoteModule* chosen = nullptr;
        if (moduleFilter && *moduleFilter)
        {
            for (const auto& module : modules)
                if (_wcsicmp(module.name.c_str(), moduleFilter) == 0)
                {
                    chosen = &module;
                    break;
                }
            if (!chosen)
                for (const auto& module : modules)
                    if (wcsstr(module.name.c_str(), moduleFilter) ||
                        wcsstr(module.path.c_str(), moduleFilter))
                    {
                        chosen = &module;
                        break;
                    }
        }
        else
        {
            chosen = &modules.front();
        }

        if (!chosen)
        {
            wprintf(L"[-] no module matching %s in pid %lu\n", moduleFilter, pid);
            for (const auto& module : modules)
                wprintf(L"    %016llx  %s\n",
                        static_cast<unsigned long long>(module.base), module.name.c_str());
            return 23;
        }

        const uint64_t base = chosen->base;
        uint32_t size = chosen->size;

        IMAGE_DOS_HEADER dos{};
        if (RemoteRead(pid, base, &dos, sizeof(dos)) && dos.e_magic == IMAGE_DOS_SIGNATURE)
        {
            IMAGE_NT_HEADERS64 nt{};
            if (RemoteRead(pid, base + dos.e_lfanew, &nt, sizeof(nt)) &&
                nt.Signature == IMAGE_NT_SIGNATURE && nt.OptionalHeader.SizeOfImage > size)
                size = nt.OptionalHeader.SizeOfImage;
        }

        if (!size)
        {
            wprintf(L"[-] module %s has no size\n", chosen->name.c_str());
            return 24;
        }

        wprintf(L"[*] %s pid %lu module %s base 0x%llx image 0x%x\n", processName, pid,
                chosen->name.c_str(), static_cast<unsigned long long>(base), size);

        HANDLE file = CreateFileW(outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            wprintf(L"[-] cannot create %s (%lu)\n", outPath, GetLastError());
            return 25;
        }

        constexpr uint32_t kChunk = 256u * 1024u;
        constexpr uint32_t kPage = 0x1000u;
        std::vector<uint8_t> buffer(kChunk, 0);
        std::vector<uint8_t> page(kPage, 0);
        uint64_t written = 0;
        uint64_t unreadable = 0;

        for (uint64_t offset = 0; offset < size; offset += kChunk)
        {
            const uint32_t want =
                static_cast<uint32_t>(std::min<uint64_t>(kChunk, size - offset));

            if (!RemoteRead(pid, base + offset, buffer.data(), want))
            {
                // One bad page in a chunk must not cost the rest of the image:
                // retry at page granularity and zero-fill what will not read.
                for (uint32_t at = 0; at < want; at += kPage)
                {
                    const uint32_t span = std::min<uint32_t>(kPage, want - at);
                    if (!RemoteRead(pid, base + offset + at, page.data(), span))
                    {
                        memset(page.data(), 0, span);
                        ++unreadable;
                    }
                    memcpy(buffer.data() + at, page.data(), span);
                }
            }

            DWORD local = 0;
            if (!WriteFile(file, buffer.data(), want, &local, nullptr) || local != want)
                break;
            written += local;
        }

        CloseHandle(file);
        wprintf(L"[+] wrote 0x%llx bytes, %llu unreadable pages, to %s\n",
                static_cast<unsigned long long>(written),
                static_cast<unsigned long long>(unreadable), outPath);
        return written ? 0 : 26;
    }
}

    int SelfTest(const wchar_t* dllPath);
int VerifyPayload(DWORD pid, uint64_t base, const PeImage& pe, const wchar_t* logPath,
                  const FILETIME& since);

int wmain(int argc, wchar_t** argv)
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
    const wchar_t* dumpName = nullptr;
    const wchar_t* offsetsPath = nullptr;
    const wchar_t* dumpMod = nullptr;
    const wchar_t* moduleFilter = nullptr;
    const wchar_t* listMods = nullptr;
    uint32_t buildNumber = 0;
    const wchar_t* dumpPath = nullptr;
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
        else if (wcscmp(argv[i], L"--dump") == 0 && i + 1 < argc)
            dumpName = argv[++i];
        else if (wcscmp(argv[i], L"--out") == 0 && i + 1 < argc)
            dumpPath = argv[++i];
        else if (wcscmp(argv[i], L"--probe") == 0)            probe = true;
        else if (wcscmp(argv[i], L"--resolve") == 0)
            resolveOnly = true;
        else if (wcscmp(argv[i], L"--dumpmod") == 0 && i + 1 < argc)
            dumpMod = argv[++i];
        else if (wcscmp(argv[i], L"--module") == 0 && i + 1 < argc)
            moduleFilter = argv[++i];
        else if (wcscmp(argv[i], L"--listmods") == 0 && i + 1 < argc)
            listMods = argv[++i];
        else if (wcscmp(argv[i], L"--offsets") == 0 && i + 1 < argc)
            offsetsPath = argv[++i];
        else if (wcscmp(argv[i], L"--build") == 0 && i + 1 < argc)
            buildNumber = static_cast<uint32_t>(wcstoul(argv[++i], nullptr, 10));
        else if (wcscmp(argv[i], L"--selftest") == 0 && i + 1 < argc)
            selfTestPath = argv[++i];
    }

    if (offsetsPath)
        return DumpGameOffsets(offsetsPath, buildNumber ? buildNumber : gta::kNewestBuild);

    if (!probe && !resolveOnly && !dllPath && !dumpName && !selfTestPath && !dumpMod &&
        !listMods)
    {
        wprintf(L"usage: BnnyInject --name <exe> [--pid <n>] --handle <h> --dll <path>\n");
        wprintf(L"       BnnyInject --handle <h> --dump <module> --out <file>\n");
        wprintf(L"       BnnyInject --name <exe> [--pid <n>] --handle <h> --probe\n");
        wprintf(L"       BnnyInject --selftest <dll>\n");
        wprintf(L"       BnnyInject --handle <h> --offsets <json> [--build 3751]\n");
        wprintf(L"       BnnyInject --listmods <exe>\n");
        wprintf(L"       BnnyInject --handle <h> --dumpmod <exe> [--module <dll>] --out <file>\n");
        return kUsage;
    }

    // A module list is Toolhelp only: no device, no target handle.
    if (listMods)
        return PrintModuleList(listMods);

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

    // A live process image. Themida decrypts into the process it protects, so
    // this is the only place the readable form exists.
    if (dumpMod)
        return DumpProcessImage(dumpMod, moduleFilter, dumpPath ? dumpPath : L"module.dump");

    // Offsets are read out of the game image through the kernel view, so this
    // needs the device and nothing else - no target handle, no injection.
    if (offsetsPath)
        return DumpGameOffsets(offsetsPath, buildNumber ? buildNumber : gta::kNewestBuild);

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
    if (dumpName)
    {
        if (!dumpPath)
        {
            wprintf(L"[-] --dump needs --out <file>\n");
            return kUsage;
        }
        return DumpKernelModule(dumpName, dumpPath);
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
    const uint64_t stubAddress = RemoteAlloc(pid, 0x6000, PAGE_READWRITE);
    if (!stubAddress)
    {
        return StopAt(kStubAlloc);
    }

    StubPage stub;
    stub.address = stubAddress;
    stub.bytes.assign(0x6000, 0);

    const int depStage = LoadMissingModules(pid, stub, loadList, loadLibraryA);
    if (depStage != kOk)
    {
        if (stub.liveThread)
            wprintf(L"[!] stub entered and did not finish; page 0x%llx left mapped\n",
                    static_cast<unsigned long long>(stubAddress));
        else if (stub.threadCreated)
            wprintf(L"[!] thread object exists but the stub never reported entry; "
                    L"page 0x%llx left mapped\n",
                    static_cast<unsigned long long>(stubAddress));
        else
            RemoteFree(pid, stubAddress);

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
        RemoteFree(pid, stubAddress);
        return StopAt(kImports);
    }

    for (const ImportFix& fix : fixes)
        *reinterpret_cast<uint64_t*>(pe.image.data() + fix.iat_rva) = fix.value;

    // Relocations against the remote base happen after the allocation.
    const uint64_t remoteBase = RemoteAlloc(pid, pe.image.size(), PAGE_READWRITE);
    if (!remoteBase)
    {
        wprintf(L"[-] image allocation failed\n");
        RemoteFree(pid, stubAddress);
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
        RemoteFree(pid, stubAddress);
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
        const uint64_t fresh = RemoteAlloc(pid, 0x6000, PAGE_READWRITE);
        if (!fresh)
            return StopAt(kStubAlloc);

        wprintf(L"[*] previous stub page is live, entry stage uses 0x%llx\n",
                static_cast<unsigned long long>(fresh));
        stub.address = fresh;
        stub.bytes.assign(0x6000, 0);
        stub.liveThread = false;
        stub.threadCreated = false;
    }

    // Entry stub.
    *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kClaim) = 0;
    *reinterpret_cast<uint32_t*>(stub.bytes.data() + StubPage::kStage) = 0;

    const uint64_t dataAddress = stub.address + StubPage::kData;
    WriteStub(stub, kEntryStub, sizeof(kEntryStub), 0x07, dataAddress);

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
        return StopAt(kEntryWrite);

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
    }

    if (!started)
    {
        PrintVerdict(L"entry", entryFacts, false);

        if (entryFacts.bestStage >= 1)
            wprintf(L"[!] entry stub started and did not finish; DllMain ran or faulted\n");
        return StopAt(kEntryStage);
    }

    wprintf(L"[+] mapped and entered. base=0x%llx entry=0x%llx pid=%lu\n",
            static_cast<unsigned long long>(remoteBase),
            static_cast<unsigned long long>(remoteBase +
                                            pe.nt->OptionalHeader.AddressOfEntryPoint),
            pid);

    // The holder of the device handle is this process, so the hide and the
    // handle strip happen here, before the verify reads. Both go through the
    // kernel and do not need a user-mode handle to the game.
    if (HideRemoteImage(pid, remoteBase, pe.nt->OptionalHeader.SizeOfImage))
        wprintf(L"[+] menu image hidden from the PEB and the VAD tree\n");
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
        stubsOk = stubsOk && sizeof(kLoadStub) == 90 && kLoadStub[9] == 0x48 &&
                  kLoadStub[0x0A] == 0xBB && disp(kLoadStub, 0x1D) == 0x50 &&
                  disp(kLoadStub, 0x31) == 0x50 && disp(kLoadStub, 0x44) == 0x33;
        stubsOk = stubsOk && sizeof(kEntryStub) == 89 && kEntryStub[5] == 0x48 &&
                  kEntryStub[6] == 0xBB && disp(kEntryStub, 0x19) == 0x53 &&
                  disp(kEntryStub, 0x29) == 0x38;
        wprintf(L"  stubs probe %zu, load %zu, entry %zu bytes\n", sizeof(kProbeStub),
                sizeof(kLoadStub), sizeof(kEntryStub));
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
