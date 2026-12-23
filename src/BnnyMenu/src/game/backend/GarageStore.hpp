#pragma once
#include "game/gta/Vehicle.hpp"

#include <string>

namespace BnnyMenu::Garage
{
	// Writes an MPSV entry for this vehicle and points a free slot in an owned
	// garage at it. The garage script then treats the car as one the player
	// bought, so driving it in stores it instead of offering a purchase.
	//
	// This table is per process: it holds the local player's saved vehicles.
	// It cannot be written into another player's client from here.
	bool StoreVehicle(Vehicle vehicle, std::string* reason = nullptr);
}
