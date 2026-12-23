#pragma once

#include "game/gta/Player.hpp"
#include "types/script/ScriptEvent.hpp"

namespace BnnyMenu::Features
{
	// "BNRP" in ASCII. The first field the receiver checks; a random script
	// event with this index and another magic is ignored.
	constexpr int kRpGiftMagic = 0x424E5250;

	// Runs on the receiving client from the scripted-game-event hook. RP is
	// owned by the account that runs the character, so the sender cannot write
	// it: the event only asks the receiver's own client to add it.
	bool HandleRemoteRpGift(Player sender, SCRIPT_EVENT_RP_GIFT* event);

	// Runs on the sending client. One event, one recipient.
	void SendRemoteRpGift(Player target, int amount);
}
