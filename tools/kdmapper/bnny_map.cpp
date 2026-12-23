// bnny_map.cpp — kdmapper as one static library entry point.
// Stage out: 0 ok, 1 image unreadable, 2 provider failed, 3 entry status non-success.
#include "bnny_map.h"

#include "kdmapper.hpp"
#include "intel_driver.hpp"
#include "utils.hpp"

#include <vector>
#include <string>

namespace
{
    bool CaptureMapRange(ULONG64* param1, ULONG64* param2, ULONG64 allocationPtr,
                         ULONG64 allocationSize)
    {
        *param1 = allocationPtr;
        *param2 = allocationSize;
        return true;
    }

    uint32_t RandomPoolTag()
    {
        static const char alphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
        uint64_t seed = GetTickCount64() ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 17);
        char tag[4];
        for (int i = 0; i < 4; ++i)
        {
            seed = seed * 6364136223846793005ull + 1442695040888963407ull;
            tag[i] = alphabet[(seed >> 33) & 63];
        }
        return (static_cast<uint32_t>(tag[0]) << 24) | (static_cast<uint32_t>(tag[1]) << 16) |
               (static_cast<uint32_t>(tag[2]) << 8) | static_cast<uint32_t>(tag[3]);
    }

    uint64_t MapImage(std::vector<BYTE>& image, uint32_t* entryStatus, uint32_t poolTag,
                      int32_t* stageOut)
    {
        if (stageOut)
            *stageOut = 0;
        if (image.size() < 0x1000)
        {
            if (stageOut)
                *stageOut = 1;
            return 0;
        }

        intel_driver::poolTag = poolTag ? poolTag : RandomPoolTag();
        NTSTATUS status = static_cast<NTSTATUS>(0xC0000001);
        ULONG64 base = 0;
        const kdmapper::AllocationMode modes[2] = {
            kdmapper::AllocationMode::AllocateIndependentPages,
            kdmapper::AllocationMode::AllocatePool};

        for (int pass = 0; pass < 2 && base == 0; ++pass)
        {
            if (!NT_SUCCESS(intel_driver::Load()) ||
                intel_driver::hDevice == INVALID_HANDLE_VALUE)
            {
                if (stageOut)
                    *stageOut = 2;
                return 0;
            }

            base = kdmapper::MapDriver(image.data(), 0, 0, false, true, modes[pass], false,
                                       &CaptureMapRange, &status);
            intel_driver::Unload();
        }

        if (entryStatus)
            *entryStatus = static_cast<uint32_t>(status);
        if (base == 0 && stageOut)
            *stageOut = 3;
        return base;
    }
} // namespace

extern "C" uint64_t __stdcall bnny_map_driver_file(const wchar_t* path,
                                                   uint32_t* entry_status,
                                                   uint32_t pool_tag, int32_t* stage_out)
{
    std::vector<BYTE> image;
    if (!path || !kdmUtils::ReadFileToMemory(path, &image))
    {
        if (stage_out)
            *stage_out = 1;
        return 0;
    }
    return MapImage(image, entry_status, pool_tag, stage_out);
}

extern "C" uint64_t __stdcall bnny_map_driver_memory(const uint8_t* data, uint32_t size,
                                                     uint32_t* entry_status,
                                                     uint32_t pool_tag, int32_t* stage_out)
{
    if (!data || size < 0x1000)
    {
        if (stage_out)
            *stage_out = 1;
        return 0;
    }
    std::vector<BYTE> image(data, data + size);
    return MapImage(image, entry_status, pool_tag, stage_out);
}

extern "C" void __stdcall bnny_unload_provider(void)
{
    intel_driver::Unload();
}
