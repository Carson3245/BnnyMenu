#include "core/backend/ScriptMgr.hpp"
#include "core/frontend/widgets/imgui_colors.h"
#include "game/backend/Players.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/frontend/ChatDisplay.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Packet.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/rlGamerInfo.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace
{
	bool ShowTextBox(std::string_view title, char* buf, int max_length)
	{
		int font_flags = 256;
		font_flags |= 64;
		MISC::NEXT_ONSCREEN_KEYBOARD_RESULT_WILL_DISPLAY_USING_THESE_FONTS(font_flags);
		MISC::DISPLAY_ONSCREEN_KEYBOARD(0, title.data(), nullptr, buf, nullptr, nullptr, nullptr, max_length);

		while (true)
		{
			BnnyMenu::ChatDisplay::MarkAccessed();
			BnnyMenu::ScriptMgr::Yield();
			int update_res = MISC::UPDATE_ONSCREEN_KEYBOARD();

			if (update_res == 1)
			{
				strncpy(buf, MISC::GET_ONSCREEN_KEYBOARD_RESULT(), max_length);
				return true;
			}
			else if (update_res == 2 || update_res == 3)
			{
				MISC::CANCEL_ONSCREEN_KEYBOARD();
				return false;
			}
		}
	}
}

namespace BnnyMenu::Features
{
	class ChatSpoof : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!*Pointers.IsSessionStarted || !player.IsValid())
				return;

			auto info = player.GetGamerInfo();
			if (!info)
				return;

			char buffer[256]{};
			const std::string title = "Message As " + std::string(player.GetName());
			if (!ShowTextBox(title, buffer, sizeof(buffer)))
				return;

			// Same chat packet the game builds, with the target's handle in the
			// sender field. Every other client renders the message as theirs.
			static const GUID guid = {0xa88961c7, 0xb4c8, 0x4a16, {0xa6, 0x48, 0xac, 0x2d, 0x8c, 0x93, 0x0, 0xdb}};
			char guid_str[40];
			std::sprintf(guid_str, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", guid.Data1, guid.Data2, guid.Data3, guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3], guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);

			Packet pkt;
			pkt.WriteMessageHeader(rage::netMessage::Type::TextMessage);
			pkt.GetBuffer().WriteString(buffer, sizeof(buffer));
			pkt.GetBuffer().WriteString(guid_str, sizeof(guid_str));
			info->m_GamerHandle.Serialize(pkt);
			pkt.GetBuffer().Write<bool>(false, 1);

			for (auto& [id, other] : Players::GetPlayers())
				if (other.IsValid() && !other.IsLocal())
					pkt.Send(other.GetMessageId());

			ChatDisplay::Show(player.GetName(), buffer, ImGui::Colors::Red);
		}
	};

	static ChatSpoof _ChatSpoof{"chatspoof", "Chat As Player", "Sends a chat message that appears to come from the selected player.", 0, false};
}
