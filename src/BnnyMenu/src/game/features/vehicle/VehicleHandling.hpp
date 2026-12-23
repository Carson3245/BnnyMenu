#pragma once
#include "game/gta/Vehicle.hpp"

namespace BnnyMenu::Features
{
	// The four numbers the handling editor changes. They live in CHandlingData,
	// the block handling.meta fills, read through CVehicle + 0x960. A wrong
	// offset table is caught by the mass check before any write.
	struct HandlingValues
	{
		float speed;        // fInitialDriveMaxFlatVel: redline in top gear
		float acceleration; // fInitialDriveForce: drive force multiplier
		float traction;     // fTractionCurveMax: grip
		float brakes;       // fBrakeForce: deceleration multiplier
	};

	class VehicleHandling
	{
	public:
		static bool Read(Vehicle veh, HandlingValues& out);
		static bool Write(Vehicle veh, const HandlingValues& values);

		// Keeps the first values seen for a handling block, so Reset returns the
		// car to what it had before this editor touched it. Re-entering the same
		// car does not overwrite the saved values.
		static bool Capture(Vehicle veh);
		static bool Reset(Vehicle veh);
		static bool HasStock();
		static HandlingValues Stock();
	};
}
