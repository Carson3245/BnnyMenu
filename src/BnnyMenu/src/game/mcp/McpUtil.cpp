#include "McpUtil.hpp"

#include "common.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace BnnyMenu::Mcp
{
	std::string Hex(uint64_t value, int width)
	{
		std::ostringstream out;
		out << "0x" << std::hex << std::uppercase << std::setw(width) << std::setfill('0') << value;
		return out.str();
	}

	std::string ToHex(const void* data, size_t len)
	{
		if (!data || !len)
			return {};

		static constexpr char kDigits[] = "0123456789ABCDEF";
		const auto bytes = static_cast<const uint8_t*>(data);
		std::string out(len * 2, '\0');
		for (size_t i = 0; i < len; i++)
		{
			out[i * 2]     = kDigits[bytes[i] >> 4];
			out[i * 2 + 1] = kDigits[bytes[i] & 0x0F];
		}
		return out;
	}

	uint64_t FromHex(const std::string& text)
	{
		uint64_t value = 0;
		for (char c : text)
		{
			int digit;
			if (c >= '0' && c <= '9')
				digit = c - '0';
			else if (c >= 'a' && c <= 'f')
				digit = c - 'a' + 10;
			else if (c >= 'A' && c <= 'F')
				digit = c - 'A' + 10;
			else
				continue;
			value = (value << 4) | static_cast<uint64_t>(digit);
		}
		return value;
	}

	namespace
	{
		// One region check that both the read and the write path use. A region
		// with PAGE_GUARD or PAGE_NOACCESS is treated as unreadable even though
		// VirtualQuery would report it committed.
		bool RegionOk(uintptr_t address, size_t len, bool for_write)
		{
			if (!address || !len || len > 0x4000000)
				return false;

			MEMORY_BASIC_INFORMATION mbi{};
			if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &mbi, sizeof(mbi)) != sizeof(mbi))
				return false;
			if (mbi.State != MEM_COMMIT)
				return false;
			if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
				return false;

			const auto region_end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
			if (address + len > region_end)
				return false;

			if (for_write)
			{
				const DWORD writable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
				if (!(mbi.Protect & writable) && !(mbi.Protect & PAGE_EXECUTE_READ))
					return false;
			}
			return true;
		}
	}

	bool ReadSafe(uintptr_t address, void* out, size_t len)
	{
		if (!out || !RegionOk(address, len, false))
			return false;
		std::memcpy(out, reinterpret_cast<const void*>(address), len);
		return true;
	}

	bool WriteSafe(uintptr_t address, const void* in, size_t len)
	{
		if (!in || !RegionOk(address, len, true))
			return false;

		DWORD old{};
		if (!VirtualProtect(reinterpret_cast<LPVOID>(address), len, PAGE_EXECUTE_READWRITE, &old))
			return false;
		std::memcpy(reinterpret_cast<void*>(address), in, len);
		VirtualProtect(reinterpret_cast<LPVOID>(address), len, old, &old);
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), len);
		return true;
	}

	std::vector<uint8_t> ReadBytes(uintptr_t address, size_t len)
	{
		std::vector<uint8_t> out(len);
		if (!ReadSafe(address, out.data(), len))
			out.clear();
		return out;
	}

	bool WriteBytes(uintptr_t address, const std::vector<uint8_t>& bytes)
	{
		return !bytes.empty() && WriteSafe(address, bytes.data(), bytes.size());
	}

	namespace
	{
		struct PatternByte
		{
			uint8_t Value;
			uint8_t Mask;
			bool Any;
		};

		int HexDigit(char c)
		{
			if (c >= '0' && c <= '9')
				return c - '0';
			if (c >= 'a' && c <= 'f')
				return c - 'a' + 10;
			if (c >= 'A' && c <= 'F')
				return c - 'A' + 10;
			return -1;
		}

		bool ParsePattern(const std::string& pattern, std::vector<PatternByte>& out)
		{
			out.clear();
			std::string token;
			for (size_t i = 0; i <= pattern.size(); i++)
			{
				const char c = i < pattern.size() ? pattern[i] : ' ';
				if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '?')
				{
					token.push_back(c);
					if (c == '\0')
						break;
					continue;
				}

				if (c == '?')
				{
					// A standalone '?' is one wildcard byte; "??" also collapses
					// to one because the next '?' lands in the same empty token.
					if (token.empty() || token == "?")
					{
						out.push_back({0, 0, true});
						token.clear();
						continue;
					}
					token.push_back(c);
					continue;
				}

				if (token.empty())
					continue;

				PatternByte pb{0, 0, false};
				for (char t : token)
				{
					if (t == '?')
					{
						pb.Mask = static_cast<uint8_t>(pb.Mask << 4);
						pb.Value = static_cast<uint8_t>(pb.Value << 4);
						continue;
					}
					const int digit = HexDigit(t);
					if (digit < 0)
						return false;
					pb.Value = static_cast<uint8_t>((pb.Value << 4) | digit);
					pb.Mask  = static_cast<uint8_t>((pb.Mask << 4) | 0x0F);
				}
				pb.Any = pb.Mask == 0;
				out.push_back(pb);
				token.clear();
			}
			return !out.empty();
		}
	}

	uintptr_t FindPattern(uintptr_t begin, size_t size, const std::string& pattern)
	{
		if (!begin || !size)
			return 0;

		std::vector<PatternByte> parsed;
		if (!ParsePattern(pattern, parsed) || size < parsed.size())
			return 0;

		const bool solid = std::all_of(parsed.begin(), parsed.end(), [](const PatternByte& b) { return !b.Any && b.Mask == 0xFF; });
		const auto* base = reinterpret_cast<const uint8_t*>(begin);

		if (solid)
		{
			std::vector<uint8_t> needle;
			needle.reserve(parsed.size());
			for (auto& b : parsed)
				needle.push_back(b.Value);

			const size_t last = size - needle.size();
			size_t i = 0;
			while (i <= last)
			{
				const void* hit = std::memchr(base + i, needle.front(), last - i + 1);
				if (!hit)
					return 0;
				const size_t at = static_cast<const uint8_t*>(hit) - base;
				if (std::memcmp(base + at, needle.data(), needle.size()) == 0)
					return begin + at;
				i = at + 1;
			}
			return 0;
		}

		for (size_t i = 0; i + parsed.size() <= size; i++)
		{
			bool match = true;
			for (size_t j = 0; j < parsed.size(); j++)
			{
				if (parsed[j].Any)
					continue;
				if ((base[i + j] & parsed[j].Mask) != (parsed[j].Value & parsed[j].Mask))
				{
					match = false;
					break;
				}
			}
			if (match)
				return begin + i;
		}
		return 0;
	}

	std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	std::string Trim(std::string s)
	{
		while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
			s.erase(s.begin());
		while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
			s.pop_back();
		return s;
	}

	std::vector<std::string> Split(const std::string& s, char sep)
	{
		std::vector<std::string> out;
		std::string cur;
		for (char c : s)
		{
			if (c == sep)
			{
				out.push_back(cur);
				cur.clear();
			}
			else
			{
				cur.push_back(c);
			}
		}
		out.push_back(cur);
		return out;
	}
}
