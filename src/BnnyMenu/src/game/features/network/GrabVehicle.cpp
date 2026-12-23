#include "core/backend/ScriptMgr.hpp"
#include "game/backend/Self.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Vehicle.hpp"
#include "game/pointers/Pointers.hpp"

namespace BnnyMenu::Features
{
	class GrabVehicle : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (!ped.IsValid())
				return;

			auto vehicle = ped.GetVehicle();
			if (!vehicle.IsValid())
				return;

			// Same migration the gift uses, pointed the other way: the net object
			// moves onto this machine before control is requested, so the target
			// stops owning the car.
			if (auto object = vehicle.GetNetworkObject())
			{
				Pointers.MigrateObject(Self::GetPlayer().GetHandle(), object, 3);
				ScriptMgr::Yield(100ms);
			}

			vehicle.RequestControl(1000);
			vehicle.ForceSync();
		}
	};

	static GrabVehicle _GrabVehicle{"grabvehicle", "Take Vehicle Ownership", "Migrates the selected player's vehicle onto your machine and takes control of it."};
}
