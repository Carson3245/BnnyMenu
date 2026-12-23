#pragma once

#include "game/gta/Player.hpp"
#include "game/gta/Vehicle.hpp"
#include "types/script/ScriptEvent.hpp"

namespace BnnyMenu::Features
{
	// "BNNY" in ASCII. The first field the receiver checks; a random script
	// event with this index and another magic is ignored.
	constexpr int kGiftClaimMagic = 0x424E4E59;

	// True when the operator has opted in to receiving claims from another
	// player running this menu.
	bool AcceptsRemoteGifts();

	// Runs on the receiving client from the scripted-game-event hook. Returns
	// true so the event continues to the game's (uninterested) script layer.
	bool HandleRemoteGiftClaim(Player sender, SCRIPT_EVENT_GIFT_CLAIM* event);

	// Runs on the sending client. Addresses one player; the claim only opens
	// if that player has Accept Gifted Cars on and is sitting in the car.
	void SendRemoteGiftClaim(Player target, Vehicle veh);
}
