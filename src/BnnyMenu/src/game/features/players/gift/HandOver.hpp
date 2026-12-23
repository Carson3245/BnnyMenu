#pragma once
#include "game/gta/Ped.hpp"
#include "game/gta/Player.hpp"
#include "game/gta/Vehicle.hpp"

#include <cstdint>
#include <string>

namespace BnnyMenu::Features
{
	// freemode's IsVehicleValidForPV. The garage refuses a model this returns
	// false for, so the gift checks it before the car is spawned. Returns true
	// when the pattern cannot be resolved: a missing signature must not block
	// a gift on its own.
	bool IsVehicleModelValidForPersonalVehicle(std::uint32_t model);

	// Result of a handover. The net object carries one owner id, and the owner
	// read after the migration is the proof that the push landed.
	enum class HandoverState
	{
		NotNetworked,  // the object never networked, or died mid-flight
		NotSeated,     // the recipient never entered the car; nothing was pushed
		OwnerStayed,   // every push sent, the owner id never read the target
		OwnerMoved,    // the target owns the object now
	};

	// The vehicle game-state flags a car bought from a site carries. All of
	// them ride the sync node, so they are set before the object moves.
	void ApplyGiftOwnershipFlags(Vehicle veh);

	// Hands an already-created, already-flagged vehicle to the target player.
	// One sync creates the clone on their machine; the migration moves the net
	// object. Retries the push and waits for the owner id to read the target.
	// The recipient must be in the car: the object is not moved while they are
	// outside it, and the seat is what makes the store flow start on their
	// client when they reach a garage.
	HandoverState HandOverVehicle(Player player, Ped ped, Vehicle veh, bool seat_player);

	// Writes the decorators the garage script reads on the client that created
	// the entity. Player_Vehicle is the only in-script bypass of the purchase
	// list, and it is also what func_1400 checks, so it is a switch and not
	// the default: with the tag present the garage skips func_1327 when its
	// active-PV check is early-outed, and refuses the car otherwise.
	bool MarkVehicleAsGifted(Vehicle veh, Player player, bool tag_as_pv = false);

	// Puts the gift in the recipient's own chat window as a normal message from
	// this client: the car's name, and the one action that keeps it (store it in
	// a garage). The garage entry itself is written by the receiving client, so
	// this is the only prompt a sender can raise.
	void NotifyGiftedVehicle(Player player, const std::string& car_name);
}
