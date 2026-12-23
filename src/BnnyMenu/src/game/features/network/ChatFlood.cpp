#include "core/backend/ScriptMgr.hpp"
#include "core/commands/IntCommand.hpp"
#include "core/commands/StringCommand.hpp"
#include "game/backend/Self.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Packet.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/rlGamerInfo.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace BnnyMenu::Features
{
	static StringCommand _ChatFloodText{"chatfloodtext", "Flood Text", "Message body used by Chat Flood", "gg"};
	static IntCommand _ChatFloodCount{"chatfloodcount", "Flood Count", "Messages per burst", 1, 100, 25};

	class ChatFlood : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!*Pointers.IsSessionStarted || !player.IsValid())
				return;

			auto self_info = Self::GetPlayer().GetGamerInfo();
			if (!self_info)
				return;

			static const GUID guid = {0xa88961c7, 0xb4c8, 0x4a16, {0xa6, 0x48, 0xac, 0x2d, 0x8c, 0x93, 0x0, 0xdb}};
			char guid_str[40];
			std::sprintf(guid_str, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", guid.Data1, guid.Data2, guid.Data3, guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3], guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);

			char buffer[256]{};
			const std::string text = _ChatFloodText.GetString();
			std::strncpy(buffer, text.c_str(), sizeof(buffer) - 1);

			const int count = std::clamp(_ChatFloodCount.GetState(), 1, 100);
			for (int i = 0; i < count; ++i)
			{
				Packet pkt;
				pkt.WriteMessageHeader(rage::netMessage::Type::TextMessage);
				pkt.GetBuffer().WriteString(buffer, sizeof(buffer));
				pkt.GetBuffer().WriteString(guid_str, sizeof(guid_str));
				self_info->m_GamerHandle.Serialize(pkt);
				pkt.GetBuffer().Write<bool>(false, 1);
				pkt.Send(player.GetMessageId());

				if ((i % 10) == 9)
					ScriptMgr::Yield();
			}
		}
	};

	static ChatFlood _ChatFlood{"chatflood", "Chat Flood", "Sends a burst of chat packets to the selected player.", 0, false};
}
