#include "Tunables.hpp"

#include "game/pointers/Pointers.hpp"

#include <fstream>
#include <mutex>
#include <unordered_map>

namespace BnnyMenu::Tunables
{
	namespace
	{
		struct Table
		{
			std::mutex Mutex;
			std::unordered_map<joaat_t, std::uint32_t> ByHash;
			std::unordered_map<std::uint32_t, joaat_t> ByIndex;
			std::vector<std::uint32_t> Hashes;     // stable, for enumeration
			bool Ready = false;
		};

		Table& Get()
		{
			static Table table;
			return table;
		}

		// The container written by the menu this table was taken from:
		//   u32 pad, u32 magic(0x6AA45F10), u32 payloadBytes, u32 pad, u32 count
		//   then count x { u32 joaat, u32 index }
		constexpr std::size_t kHeader = 20;
		constexpr std::uint32_t kRecord = 8;
		constexpr std::uint32_t kMagic = 0x6AA45F10;

		constexpr std::uint32_t kPageShift = 18;   // 0x40000 entries per page
		constexpr std::uint32_t kPageMask = 0x3FFFF;
		constexpr std::uint32_t kMaxPages = 64;    // the game uses 8; refuse the rest
	}

	std::size_t Load(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return 0;

		std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(file)),
		                              std::istreambuf_iterator<char>());
		if (raw.size() < kHeader)
			return 0;

		const auto magic = *reinterpret_cast<const std::uint32_t*>(raw.data() + 4);
		const auto count = *reinterpret_cast<const std::uint32_t*>(raw.data() + 16);
		if (magic != kMagic)
			return 0;
		if (raw.size() != kHeader + static_cast<std::size_t>(count) * kRecord)
			return 0;

		auto& table = Get();
		std::lock_guard lock(table.Mutex);

		table.ByHash.clear();
		table.ByIndex.clear();
		table.Hashes.clear();
		table.ByHash.reserve(count);
		table.ByIndex.reserve(count);
		table.Hashes.reserve(count);

		for (std::uint32_t i = 0; i < count; ++i)
		{
			const auto at = kHeader + static_cast<std::size_t>(i) * kRecord;
			const auto hash = *reinterpret_cast<const std::uint32_t*>(raw.data() + at);
			const auto index = *reinterpret_cast<const std::uint32_t*>(raw.data() + at + 4);

			table.ByHash.emplace(hash, index);
			table.ByIndex.emplace(index, hash);
			table.Hashes.push_back(hash);
		}

		table.Ready = true;
		return count;
	}

	std::optional<Entry> ByName(const std::string& name)
	{
		const auto hash = Joaat(name);
		if (auto hit = ByHash(hash))
		{
			hit->Name = nullptr; // the table stores hashes, not strings
			return hit;
		}
		return std::nullopt;
	}

	std::optional<Entry> ByHash(joaat_t hash)
	{
		auto& table = Get();
		std::lock_guard lock(table.Mutex);
		if (!table.Ready)
			return std::nullopt;

		const auto it = table.ByHash.find(hash);
		if (it == table.ByHash.end())
			return std::nullopt;

		return Entry{nullptr, it->first, it->second};
	}

	std::optional<Entry> ByIndex(std::uint32_t index)
	{
		auto& table = Get();
		std::lock_guard lock(table.Mutex);
		if (!table.Ready)
			return std::nullopt;

		const auto it = table.ByIndex.find(index);
		if (it == table.ByIndex.end())
			return std::nullopt;

		return Entry{nullptr, it->second, index};
	}

	std::size_t Size()
	{
		auto& table = Get();
		std::lock_guard lock(table.Mutex);
		return table.Hashes.size();
	}

	bool Loaded()
	{
		auto& table = Get();
		std::lock_guard lock(table.Mutex);
		return table.Ready;
	}

	std::uint64_t* Resolve(std::uint32_t index)
	{
		if (!Pointers.ScriptGlobals)
			return nullptr;

		const auto page = index >> kPageShift;
		const auto slot = index & kPageMask;
		if (page >= kMaxPages)
			return nullptr;

		const auto pages = Pointers.ScriptGlobals;
		const auto base = pages[page];
		if (!base)
			return nullptr;

		return reinterpret_cast<std::uint64_t*>(base) + slot;
	}
}
