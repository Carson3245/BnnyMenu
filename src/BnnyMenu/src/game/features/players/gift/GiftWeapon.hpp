#pragma once

#include "game/gta/Player.hpp"
#include "types/script/ScriptEvent.hpp"

#include <cstdint>

namespace BnnyMenu::Features
{
	// "BNWG" in ASCII. The first field the receiver checks; a random script
	// event with this index and another magic is ignored.
	constexpr int kWeaponGiftMagic = 0x424E5747;

	// Runs on the receiving client from the scripted-game-event hook. Gives
	// the local ped the weapon the sender named.
	bool HandleRemoteWeaponGift(Player sender, SCRIPT_EVENT_WEAPON_GIFT* event);

	// Runs on the sending client. One event, one recipient; the receiver only
	// applies it with Accept Remote Gifts on. Returns false when nothing was
	// addressed (invalid or local target).
	bool SendRemoteWeaponGift(Player target, Hash weapon, int ammo);
}
