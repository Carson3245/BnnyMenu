#include "GameOffsets.hpp"

#include <cstring>
#include <iterator>

namespace BnnyMenu::Offsets
{
	namespace
	{
		struct ParsedPattern
		{
			std::uint8_t Bytes[64];
			std::uint8_t Mask[64];
			std::size_t Length;
			bool Valid;
		};

		ParsedPattern Parse(const char* text)
		{
			ParsedPattern out{};
			const char* cursor = text;
			while (*cursor && out.Length < sizeof(out.Bytes))
			{
				while (*cursor == ' ')
					++cursor;
				if (!*cursor)
					break;

				if (*cursor == '?')
				{
					out.Bytes[out.Length] = 0;
					out.Mask[out.Length] = 0;
					++out.Length;
					++cursor;
					if (*cursor == '?')
						++cursor;
					continue;
				}

				auto nibble = [](char c) -> int {
					if (c >= '0' && c <= '9')
						return c - '0';
					if (c >= 'A' && c <= 'F')
						return c - 'A' + 10;
					if (c >= 'a' && c <= 'f')
						return c - 'a' + 10;
					return -1;
				};

				const int high = nibble(cursor[0]);
				const int low = nibble(cursor[1]);
				if (high < 0 || low < 0)
					return out; // malformed pattern, caller sees Valid == false

				out.Bytes[out.Length] = static_cast<std::uint8_t>((high << 4) | low);
				out.Mask[out.Length] = 1;
				++out.Length;
				cursor += 2;
			}

			out.Valid = out.Length >= 4;
			return out;
		}

		std::uintptr_t Scan(const ParsedPattern& pattern, std::uintptr_t base,
		                    const std::uint8_t* image, std::size_t size)
		{
			if (!pattern.Valid || !image || size < pattern.Length)
				return 0;

			const std::size_t last = size - pattern.Length;
			for (std::size_t at = 0; at <= last; ++at)
			{
				if (image[at] != pattern.Bytes[0])
					continue;

				bool hit = true;
				for (std::size_t i = 1; i < pattern.Length; ++i)
				{
					if (pattern.Mask[i] && image[at + i] != pattern.Bytes[i])
					{
						hit = false;
						break;
					}
				}

				if (hit)
					return base + at;
			}

			return 0;
		}

		std::uintptr_t FromTable(const Build& build, const char* name)
		{
			if (std::strcmp(name, "World") == 0)
				return build.World;
			if (std::strcmp(name, "ReplayInterface") == 0)
				return build.ReplayInterface;
			if (std::strcmp(name, "Viewport") == 0)
				return build.Viewport;
			if (std::strcmp(name, "Camera") == 0)
				return build.Camera;
			if (std::strcmp(name, "BlipList") == 0)
				return build.BlipList;
			return 0;
		}

		const Build* FindBuild(std::uint32_t number)
		{
			for (const Build& build : Builds)
				if (build.Number == number)
					return &build;
			return nullptr;
		}
	}

	bool Resolve(std::uintptr_t base, const std::uint8_t* image, std::size_t size,
	             std::uint32_t build)
	{
		Current = Globals{};
		Current.Build = build;

		if (!base || !image || size < 0x1000)
			return false;

		// The image passed in is .text, so the RVAs in the table (which are from
		// the module base) are only usable as addresses, not as indexes. The
		// table is therefore applied after a signature miss and pointed at the
		// module base directly.
		const Build* table = FindBuild(build);

		std::uintptr_t* slots[] = {&Current.World, &Current.ReplayInterface, &Current.Viewport,
		                           &Current.Camera, &Current.BlipList};

		bool all = true;
		for (std::size_t i = 0; i < std::size(Sites); ++i)
		{
			const Site& site = Sites[i];
			const ParsedPattern pattern = Parse(site.Pattern);
			const std::uintptr_t hit = Scan(pattern, base, image, size);

			if (hit)
			{
				std::int32_t relative = 0;
				std::memcpy(&relative, reinterpret_cast<const void*>(hit + site.DispAt), 4);
				*slots[i] = static_cast<std::uintptr_t>(
				    static_cast<std::intptr_t>(hit + site.EndAt) + static_cast<std::intptr_t>(relative));
				Current.FromSignature[i] = true;
			}
			else if (table)
			{
				const std::uintptr_t rva = FromTable(*table, site.Name);
				if (rva)
					*slots[i] = base + rva;
				else
					all = false;
			}
			else
			{
				all = false;
			}
		}

		Current.Valid = all;
		return all;
	}
}
