#pragma once
#include <chrono>
#include <unordered_set>
#include "types/network/netSocketAddress.hpp"

namespace BnnyMenu
{
	class PlayerData
	{
	public:
		bool m_IsModder{};
		bool m_RunFreemodeStateKick{};

		// The address the last frame from this player arrived on. The gamer
		// info copy stays unset or at its sentinel when the peer sits behind a
		// relay, so the IP display reads this one when it is usable.
		netSocketAddress m_ExternalAddress{};
		netSocketAddress m_InternalAddress{};
		bool m_HasAddresses{};
	};
}
