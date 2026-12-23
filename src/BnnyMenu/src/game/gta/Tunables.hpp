#pragma once
// Tunables.hpp - GTA's tunable table, addressed by name.
//
// A tunable is a named value the game reads out of its script globals. The name
// is joaat'd and used as the key; the value lives at a script global index.
// tunables.bin (36,796 records) is the hashed table, the decompiled
// tuneables_processing.c is the name list, and this reader joins them at
// runtime: a feature asks for "MAX_HEALTH_MULTIPLIER" and gets a pointer.
//
// Index encoding: page = index >> 18, slot = index & 0x3FFFF. The script global
// block is an array of page pointers, each page 0x40000 qwords.
//
// Read the value only where the game does: a tunable that is a float in the
// game is a float here. The table does not carry a type, so each call site
// states one.

#include "core/util/Joaat.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace BnnyMenu::Tunables
{
	struct Entry
	{
		const char* Name;
		joaat_t Hash;
		std::uint32_t Index;
	};

	// A curated set so a feature has something to bind without loading the
	// table. Index values measured from tunables.bin at build 1.73 - 1158.13.
	inline constexpr Entry kCommon[] = {
	    {"CASH_MULTIPLIER", "CASH_MULTIPLIER"_J, 0x40001},
	    {"XP_MULTIPLIER", "XP_MULTIPLIER"_J, 0x40002},
	    {"MAX_HEALTH_MULTIPLIER", "MAX_HEALTH_MULTIPLIER"_J, 0x40069},
	    {"MIN_HEALTH_MULTIPLIER", "MIN_HEALTH_MULTIPLIER"_J, 0x4006A},
	    {"MAX_ARMOR_MULTIPLIER", "MAX_ARMOR_MULTIPLIER"_J, 0x4006D},
	    {"EGOCHASER_HEALTH_REPLENISH_MULTIPLIER", "EGOCHASER_HEALTH_REPLENISH_MULTIPLIER"_J, 0x4006F},
	    {"BOURGEOIX_HEALTH_REPLENISH_MULTIPLIER", "BOURGEOIX_HEALTH_REPLENISH_MULTIPLIER"_J, 0x40073},
	    {"CASH_DROP_MULTIPLIER", "CASH_DROP_MULTIPLIER"_J, 0x41130},
	    {"CONTACT_MISSION_CASH_BASE_MULTIPLIER", "CONTACT_MISSION_CASH_BASE_MULTIPLIER"_J, 0x421B3},
	    {"CONTACT_MISSION_RP_BASE_MULTIPLIER", "CONTACT_MISSION_RP_BASE_MULTIPLIER"_J, 0x421D9},
	    {"PROPERTY_MULTIPLIER", "PROPERTY_MULTIPLIER"_J, 0x4004D},
	    {"CARS_WEBSITE_MULTIPLIER", "CARS_WEBSITE_MULTIPLIER"_J, 0x4004E},
	    {"BIKES_WEBSITE_MULTIPLIER", "BIKES_WEBSITE_MULTIPLIER"_J, 0x40052},
	    {"BOATS_WEBSITE_MULTIPLIER", "BOATS_WEBSITE_MULTIPLIER"_J, 0x40051},
	    {"CLOTHES_SHOP_MULTIPLIER", "CLOTHES_SHOP_MULTIPLIER"_J, 0x40049},
	    {"DISABLE_JOB_BETTING", "DISABLE_JOB_BETTING"_J, 0x41F26},
	    {"DISABLE_LOTTERY", "DISABLE_LOTTERY"_J, 0x41F12},
	    {"DISABLE_EVENT_CRATE_DROP", "DISABLE_EVENT_CRATE_DROP"_J, 0x41C6C},
	    {"DISABLE_EVENT_ARMOURED_TRUCK", "DISABLE_EVENT_ARMOURED_TRUCK"_J, 0x41C6D},
	    {"DISABLE_EVENT_HIGH_PRIORITY_VEHICLE", "DISABLE_EVENT_HIGH_PRIORITY_VEHICLE"_J, 0x41C6E},
	    {"DISABLE_EVENT_JOYRIDER", "DISABLE_EVENT_JOYRIDER"_J, 0x41C6F},
	    {"disable_snowballs", "disable_snowballs"_J, 0x42533},
	    {"disable_christmas_clothing", "disable_christmas_clothing"_J, 0x42536},
	    {"DISABLE_PV_DUPLICATE_FIX", "DISABLE_PV_DUPLICATE_FIX"_J, 0x40E5B},
	    {"DISABLE_QUICK_FIX_VEH", "DISABLE_QUICK_FIX_VEH"_J, 0x423DD},
	    {"CRATE_DROP_DISABLE_WEAPON_CHECK", "CRATE_DROP_DISABLE_WEAPON_CHECK"_J, 0x4113B},
	};

	// Loads every record of a tunables.bin. Returns the record count; zero
	// means the file did not parse and nothing was replaced.
	std::size_t Load(const std::filesystem::path& path);

	// Lookup. ByName hashes the string, so a typo is a miss rather than a
	// write to the wrong slot.
	std::optional<Entry> ByName(const std::string& name);
	std::optional<Entry> ByHash(joaat_t hash);
	std::optional<Entry> ByIndex(std::uint32_t index);

	std::size_t Size();
	bool Loaded();

	// Resolves an index to the qword the game reads. Null when the page table
	// is not up (no session), the index is out of range, or the page pointer is
	// not readable.
	std::uint64_t* Resolve(std::uint32_t index);

	template<typename T>
	T* Get(std::uint32_t index)
	{
		return reinterpret_cast<T*>(Resolve(index));
	}

	// Writes through the same resolution. Returns false when the address could
	// not be resolved, so a caller can report instead of faulting.
	template<typename T>
	bool Set(std::uint32_t index, T value)
	{
		T* at = Get<T>(index);
		if (!at)
			return false;
		*at = value;
		return true;
	}
}
