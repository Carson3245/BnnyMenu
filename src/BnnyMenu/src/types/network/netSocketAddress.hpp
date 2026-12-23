#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

struct netSocketAddress
{
	union {
		uint32_t m_Packed;
		struct
		{
			uint8_t m_Field4;
			uint8_t m_Field3;
			uint8_t m_Field2;
			uint8_t m_Field1;
		};
	} m_IpAddress;
	std::uint16_t m_Port;
};
static_assert(sizeof(netSocketAddress) == 0x08);

// True when the address holds an IPv4 that a player can sit behind. The
// connection layer fills 0.0.0.0 when it has no address for the peer, and
// 255.255.255.255 when the peer hides its address. Neither one is a player.
inline bool IsUsableAddress(const netSocketAddress& address)
{
	const std::uint8_t first = address.m_IpAddress.m_Field1;
	return address.m_IpAddress.m_Packed != 0 && first != 0 && first != 127 && first != 255;
}

inline std::string AddressToString(const netSocketAddress& address)
{
	char text[16]{};
	std::snprintf(text, sizeof(text), "%u.%u.%u.%u",
	    static_cast<unsigned>(address.m_IpAddress.m_Field1),
	    static_cast<unsigned>(address.m_IpAddress.m_Field2),
	    static_cast<unsigned>(address.m_IpAddress.m_Field3),
	    static_cast<unsigned>(address.m_IpAddress.m_Field4));
	return text;
}
