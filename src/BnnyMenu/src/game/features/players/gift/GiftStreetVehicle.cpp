#include "HandOver.hpp"

#include "core/frontend/Notifications.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/features/vehicle/GarageStoreRules.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Pools.hpp"

#include <format>

namespace BnnyMenu::Features
{
	// Decorator strip for the car a stock recipient is in, or the closest empty
	// one. Port of rjp421/BnnyMenu combined GiftVehicle.cpp to this tree.
	// The garage reads decorators, not the net owner: clearing the veto marks
	// lets the recipient's own client store the car through the normal flow.
	class GiftStreetVehicle : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		static constexpr float MaxDistance = 10.0f;

		// The car the player is in, else the nearest vehicle with no driver.
		static Vehicle FindVehicle(Ped ped)
		{
			if (auto veh = ped.GetVehicle())
				return veh;

			auto pos = ped.GetPosition();
			Vehicle closest = nullptr;
			float closestDistance = MaxDistance;
			for (auto veh : Pools::GetVehicles())
			{
				if (!veh || VEHICLE::GET_PED_IN_VEHICLE_SEAT(veh.GetHandle(), -1, false))
					continue;

				float distance = veh.GetPosition().GetDistance(pos);
				if (distance < closestDistance)
				{
					closest = veh;
					closestDistance = distance;
				}
			}
			return closest;
		}

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (!ped)
				return;

			auto veh = FindVehicle(ped);
			if (!veh)
			{
				Notifications::Show("Gift Street Vehicle", std::format("No vehicle near {}", player.GetName()), NotificationType::Error);
				return;
			}

			if (!IsVehicleModelValidForPersonalVehicle(veh.GetModel()))
			{
				Notifications::Show("Gift Street Vehicle", "This vehicle can't be stored in a garage", NotificationType::Error);
				return;
			}

			if (IsPurchaseGatedVehicleModel(veh.GetModel()))
			{
				Notifications::Show("Gift Street Vehicle", std::format("The {} has to be bought to be stored, use a street model", veh.GetFullName()), NotificationType::Error);
				return;
			}

			auto handle = veh.GetHandle();
			if (DECORATOR::DECOR_EXIST_ON(handle, "Player_Vehicle"))
			{
				Notifications::Show("Gift Street Vehicle", "This is a personal vehicle", NotificationType::Error);
				return;
			}

			if (!veh.RequestControl())
			{
				Notifications::Show("Gift Street Vehicle", "Couldn't take control of the vehicle", NotificationType::Error);
				return;
			}

			// The four marks the garage checks before it writes a slot: another
			// player's mods, the "not allowed as saved" veto, the test-drive flag,
			// and the two MPBitset veto bits (19, 20).
			DECORATOR::DECOR_REMOVE(handle, "Veh_Modded_By_Player");
			DECORATOR::DECOR_REMOVE(handle, "Not_Allow_As_Saved_Veh");
			DECORATOR::DECOR_REMOVE(handle, "TestDrive");
			if (DECORATOR::DECOR_EXIST_ON(handle, "MPBitset"))
				DECORATOR::DECOR_SET_INT(handle, "MPBitset", DECORATOR::DECOR_GET_INT(handle, "MPBitset") & ~((1 << 19) | (1 << 20)));

			Notifications::Show("Gift Street Vehicle", std::format("{} can now store the {} in a personal garage. Don't drive it yourself first", player.GetName(), veh.GetFullName()));
			NotifyGiftedVehicle(player, veh.GetFullName());
		}
	};

	static GiftStreetVehicle _GiftStreetVehicle{"giftstreet", "Gift Street Vehicle", "Strips the veto decorators from the car the selected player is in, or the closest empty one, so their stock client can store it in a garage. Street models only.", 0, false};
}
