// offsets.cpp — C++20, Windows x64: image-range signature scan with wildcard masks
#include "offsets.h"

#include <Windows.h>
#include <cstring>

namespace mc::offsets {

namespace {

struct CompiledPattern
{
    std::uint8_t  bytes[64];
    std::uint8_t  mask[64];
    std::size_t   len;
};

constexpr int hex_nibble(char c) noexcept
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool compile(std::string_view sig, CompiledPattern& out) noexcept
{
    out.len = 0;
    for (std::size_t i = 0; i < sig.size();)
    {
        if (sig[i] == ' ') { ++i; continue; }
        if (out.len >= sizeof(out.bytes)) return false;
        if (sig[i] == '?')
        {
            out.bytes[out.len] = 0;
            out.mask[out.len] = 0;
            ++out.len;
            ++i;
            if (i < sig.size() && sig[i] == '?') ++i; // "??" token
            continue;
        }
        const int hi = hex_nibble(sig[i]);
        const int lo = i + 1 < sig.size() ? hex_nibble(sig[i + 1]) : -1;
        if (hi < 0 || lo < 0) return false;
        out.bytes[out.len] = static_cast<std::uint8_t>((hi << 4) | lo);
        out.mask[out.len] = 0xFF;
        ++out.len;
        i += 2;
    }
    return out.len > 0;
}

struct ImageRange
{
    const std::uint8_t* begin;
    std::size_t          size;
};

std::size_t collect_ranges(void* module_base, ImageRange* ranges, std::size_t cap) noexcept
{
    const auto base = static_cast<const std::uint8_t*>(module_base);
    const auto dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;

    std::size_t count = 0;
    const auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections && count < cap; ++i)
    {
        if (sec[i].SizeOfRawData == 0) continue; // virtual-only, no bytes to scan
        ranges[count++] = { base + sec[i].VirtualAddress, sec[i].SizeOfRawData };
    }
    return count;
}

std::size_t count_matches(const ImageRange* ranges, std::size_t range_count,
                          const CompiledPattern& p, std::uintptr_t base_va,
                          std::uintptr_t* first) noexcept
{
    std::size_t hits = 0;
    for (std::size_t r = 0; r < range_count; ++r)
    {
        const auto& range = ranges[r];
        if (range.size < p.len) continue;
        const std::size_t max = range.size - p.len;
        for (std::size_t i = 0; i <= max; ++i)
        {
            bool match = true;
            for (std::size_t j = 0; j < p.len; ++j)
            {
                if (p.mask[j] && range.begin[i + j] != p.bytes[j]) { match = false; break; }
            }
            if (!match) continue;
            ++hits;
            if (hits == 1 && first)
                *first = reinterpret_cast<std::uintptr_t>(range.begin + i) - base_va;
        }
    }
    return hits;
}

} // namespace

std::optional<std::uintptr_t> resolve_one(void* module_base, std::string_view sig) noexcept
{
    CompiledPattern p{};
    if (!compile(sig, p)) return std::nullopt;

    ImageRange ranges[96]{};
    const std::size_t range_count = collect_ranges(module_base, ranges, 96);
    if (range_count == 0) return std::nullopt;

    std::uintptr_t first = 0;
    if (count_matches(ranges, range_count, p, reinterpret_cast<std::uintptr_t>(module_base), &first) != 1)
        return std::nullopt;
    return first;
}

ResolveReport resolve_all(void* module_base) noexcept
{
    ResolveReport report;
    ImageRange ranges[96]{};
    const std::size_t range_count = collect_ranges(module_base, ranges, 96);
    const auto base_va = reinterpret_cast<std::uintptr_t>(module_base);

    for (const auto& def : kPatterns)
    {
        CompiledPattern p{};
        if (!compile(def.sig, p) || range_count == 0)
        {
            report.missing.push_back(def.name);
            continue;
        }
        std::uintptr_t first = 0;
        const std::size_t hits = count_matches(ranges, range_count, p, base_va, &first);
        if (hits == 0)
            report.missing.push_back(def.name);
        else if (hits > 1)
            report.ambiguous.push_back(def.name);
        else
            report.resolved.push_back({def.name, first});
    }
    return report;
}

} // namespace mc::offsets
