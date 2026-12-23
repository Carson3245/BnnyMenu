#include "GarageStore.hpp"

#include "game/backend/PersonalVehicles.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/ScriptGlobal.hpp"
#include "types/script/globals/MPSV.hpp"

#include <cstdio>
#include <cstring>
#include <ctime>

namespace BnnyMenu::Garage
{
	// Same map SetGarage() and the garage script use: global[offset + slot]
	// holds the MPSV index + 1 of the car parked there.
	static constexpr int kGarageSlotGlobal = 1945138;
	static constexpr int kMPSVSlots = 607;

	bool StoreVehicle(Vehicle vehicle, std::string* reason)
	{
		const auto fail = [&](const char* why) {
			if (reason)
				*reason = why;
			return false;
		};

		if (!vehicle.IsValid())
			return fail("No vehicle.");

		auto mpsv = MPSV::Get();
		if (!mpsv)
			return fail("freemode is not running yet.");

		// The array's own count guards the loop; a later title update that grows
		// it must not index past the struct this build compiled against.
		const int declared = *reinterpret_cast<int*>(mpsv);
		const int limit = (declared > 0 && declared <= kMPSVSlots) ? declared : kMPSVSlots;

		int entryIndex = -1;
		for (int i = 0; i < limit; ++i)
		{
			if (!STREAMING::IS_MODEL_A_VEHICLE(mpsv->Entries[i].VehicleModel))
			{
				entryIndex = i;
				break;
			}
		}

		if (entryIndex < 0)
			return fail("every saved-vehicle slot is in use.");

		int garageOffset = 0;
		int garageSlot = 0;
		if (!PersonalVehicles::FindFreeGarageSlot(garageOffset, garageSlot))
			return fail("no owned garage has a free slot.");

		const int handle = vehicle.GetHandle();
		MPSV_Entry& data = mpsv->Entries[entryIndex];
		std::memset(&data, 0, sizeof(MPSV_Entry));

		// The script arrays carry their own lengths; zero leaves the script
		// reading an empty list where it expects 49 mod slots.
		data.ModTypes.Size = 49;
		data.ModVariation.Size = 2;

		data.VehicleModel = vehicle.GetModel();
		std::snprintf(data.NumberPlateText.Data, sizeof(data.NumberPlateText.Data), "%s",
		              vehicle.GetPlateText().c_str());
		data.NumberPlateTextIndex = VEHICLE::GET_VEHICLE_NUMBER_PLATE_TEXT_INDEX(handle);

		int primary = 0;
		int secondary = 0;
		VEHICLE::GET_VEHICLE_COLOURS(handle, &primary, &secondary);
		data.Colours1 = primary;
		data.Colours2 = secondary;

		int pearlescent = 0;
		int wheelColour = 0;
		VEHICLE::GET_VEHICLE_EXTRA_COLOURS(handle, &pearlescent, &wheelColour);
		data.ExtraColours1 = pearlescent;
		data.ExtraColours2 = wheelColour;

		data.WheelType  = VEHICLE::GET_VEHICLE_WHEEL_TYPE(handle);
		data.WindowTint = VEHICLE::GET_VEHICLE_WINDOW_TINT(handle);
		data.Livery     = VEHICLE::GET_VEHICLE_LIVERY(handle);

		for (int slot = 0; slot < 49; ++slot)
			data.ModTypes[slot] = VEHICLE::GET_VEHICLE_MOD(handle, slot);

		data.IsPersonalVehicle    = 1;
		data.PersonalVehicleSlot  = garageSlot;
		data.PlayerIndex          = Self::GetPlayer().GetId();
		data.ObtainedTime         = static_cast<int>(std::time(nullptr));
		data.PurchasePrice        = 0;
		NETWORK::NETWORK_HANDLE_FROM_PLAYER(Self::GetPlayer().GetId(), &data.GamerHandle, 13);

		auto slotCell = ScriptGlobal(kGarageSlotGlobal).At(garageOffset).At(garageSlot).As<int*>();
		if (!slotCell)
			return fail("the garage slot table is not readable.");

		*slotCell = entryIndex + 1;
		return true;
	}
}
