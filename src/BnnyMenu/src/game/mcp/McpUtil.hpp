#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace BnnyMenu::Mcp
{
	std::string Hex(uint64_t value, int width = 0);
	std::string ToHex(const void* data, size_t len);
	uint64_t FromHex(const std::string& text);

	// Guarded reads and writes. Every call does a VirtualQuery first, so a bad
	// address returns false instead of faulting the game thread. Writes switch
	// the page to RWX for the duration of the copy and flush the icache.
	bool ReadSafe(uintptr_t address, void* out, size_t len);
	bool WriteSafe(uintptr_t address, const void* in, size_t len);
	std::vector<uint8_t> ReadBytes(uintptr_t address, size_t len);
	bool WriteBytes(uintptr_t address, const std::vector<uint8_t>& bytes);

	template<typename T>
	bool Read(uintptr_t address, T& out)
	{
		return ReadSafe(address, &out, sizeof(T));
	}

	template<typename T>
	bool Write(uintptr_t address, const T& value)
	{
		return WriteSafe(address, &value, sizeof(T));
	}

	// Masked byte scan. Tokens are two hex digits or a wildcard; a nibble
	// wildcard ("4?", "?C") is honoured. Returns the first hit or 0.
	uintptr_t FindPattern(uintptr_t begin, size_t size, const std::string& pattern);

	std::string Lower(std::string s);
	std::string Trim(std::string s);
	std::vector<std::string> Split(const std::string& s, char sep);
}
