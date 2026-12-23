#include "game/commands/PlayerCommand.hpp"
#include "types/script/ScriptEvent.hpp"

namespace BnnyMenu::Features
{
	class BailKick : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			SCRIPT_EVENT_NETWORK_BAIL event;
			event.Send(player.GetId());
		}
	};

	static BailKick _BailKick{"bailkick", "Network Bail Kick", "Sends a network bail event to the selected player, dropping them out of the session."};
}
