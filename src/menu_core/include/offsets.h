// offsets.h — C++20, Windows x64: runtime signature resolver against a loaded game image
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "patterns_data.h"
#include "pointers_data.h"

namespace mc::offsets {

struct ResolvedOffset
{
    std::string_view name;
    std::uintptr_t   rva;
};

struct ResolveReport
{
    std::vector<ResolvedOffset>   resolved;
    std::vector<std::string_view> missing;
    std::vector<std::string_view> ambiguous;

    [[nodiscard]] bool complete() const noexcept
    {
        return missing.empty() && ambiguous.empty();
    }
};

// A loaded PE image range: [begin, begin+size) is the whole mapped image starting at the
// module base, so RVAs index it directly. Sections with no in-memory bytes are zero-filled
// by the OS and are still part of the range; they simply never match.
struct ImageSpan
{
    const std::uint8_t* begin = nullptr;
    std::size_t          size  = 0;

    [[nodiscard]] bool valid() const noexcept { return begin && size > 16; }
};

// Builds the span from a module base pointer by reading the PE headers. Returns an empty
// span when the base does not point at a valid PE32+ image.
ImageSpan image_span(const void* module_base) noexcept;

// Controls how many hits a pattern may gather before the scan gives up counting.
// A pattern with more matches than cap is reported ambiguous, never resolved.
inline constexpr std::size_t kMatchCap = 64;

struct ScanOutcome
{
    std::uintptr_t first_rva = 0;
    std::size_t    hits      = 0;
};

// Byte-exact single pattern scan over one span. `sig` uses the patterns.json grammar:
// two hex digits per byte, "?" wildcarding one byte. Returns hits == 0 when not found and
// hits > 1 when ambiguous. Scans the entire image, not just sections with raw data.
ScanOutcome scan_one(ImageSpan image, std::string_view sig) noexcept;

// Scans every pattern in kPatterns against |image|. Fails closed: a pattern lands in
// resolved only when it matched exactly once.
ResolveReport resolve_all(ImageSpan image) noexcept;

// Single-pattern scan; std::nullopt unless the pattern matched exactly once.
std::optional<std::uintptr_t> resolve_one(ImageSpan image, std::string_view sig) noexcept;

// ---- pointer arithmetic helpers (x64 RIP-relative) --------------------------------

// Reads the signed 32-bit displacement at |at| as a RIP-relative operand whose instruction
// ends at |at| + |disp_len| + |next_len|, and returns the absolute target. Returns 0 when
// |at| or the displacement lies outside |image|.
std::uintptr_t read_rip32(ImageSpan image, std::uintptr_t at, std::size_t disp_len = 4,
                          std::size_t next_len = 0) noexcept;

// Resolves one OpListDef against a raw hit RVA and returns the final absolute address.
// Returns 0 when any op reads outside |image|.
std::uintptr_t eval_ops(ImageSpan image, std::span<const OpDef> ops, std::uintptr_t hit_rva) noexcept;

// Resolves the ops for one pointer target (kPointerTargets[index]) from its pattern hit.
std::uintptr_t eval_target(ImageSpan image, const PointerTargetDef& target,
                           std::uintptr_t hit_rva) noexcept;

// ---- live image ---------------------------------------------------------------------

// True when |pid| holds a loaded module whose base name matches |module_name|
// (case-insensitive, e.g. "GTA5_Enhanced.exe").
std::optional<void*> find_module_base(std::uint32_t pid, std::string_view module_name) noexcept;

// Reads up to |size| bytes from another process. Returns the number of bytes read, 0 on
// failure.
std::size_t read_process(std::uint32_t pid, std::uintptr_t address, void* buffer,
                         std::size_t size) noexcept;

// Snapshot of a module's full image in another process, taken once and held for scanning.
struct ImageSnapshot
{
    std::vector<std::uint8_t> bytes;
    std::uintptr_t            base = 0;

    [[nodiscard]] bool valid() const noexcept { return !bytes.empty(); }
    [[nodiscard]] ImageSpan span() const noexcept
    {
        return {bytes.data(), bytes.size()};
    }
};

// Copies the mapped image of |module_name| out of |pid|. On failure |out.bytes| is empty.
bool snapshot_module(std::uint32_t pid, std::string_view module_name, ImageSnapshot& out) noexcept;

// Resolves every pointer target in kPointerTargets for |pid|. |resolved| is a byte buffer
// the size of mc::game::Pointers; |resolved_count| counts the members that landed. Returns
// false when the main module or socialclub is not loaded.
struct PointerResult
{
    std::vector<std::string> missing;   // pattern names that never resolved
    std::vector<std::string> ambiguous;
    std::size_t              resolved = 0;
};

PointerResult resolve_pointers(std::uint32_t pid, std::vector<std::uint8_t>& resolved) noexcept;

// Writes the JSON report of every pattern in kPatterns against the live image of |pid|.
bool write_report(std::uint32_t pid, std::string_view module_name, const std::string& path) noexcept;

} // namespace mc::offsets
