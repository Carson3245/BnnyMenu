#pragma once

#include <cstdint>

namespace BnnyMenu::Features
{
	// True for the models the garage script refuses to store unless the car is
	// already the player's own active personal vehicle (func_1327 in
	// am_mp_*_garage, build 1.0.1158.16). A gifted car is never the active PV
	// entity on the recipient's client, so a stock recipient gets "You must
	// purchase this vehicle to store it in your Garage" for these models.
	bool IsPurchaseGatedVehicleModel(std::uint32_t model);
}
