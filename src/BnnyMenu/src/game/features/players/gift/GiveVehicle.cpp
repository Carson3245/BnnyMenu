#include "game/commands/PlayerCommand.hpp"
#include "HandOver.hpp"
#include "core/commands/BoolCommand.hpp"
#include "core/commands/StringCommand.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/features/vehicle/GarageStoreRules.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Vehicle.hpp"
#include "game/pointers/Pointers.hpp"

namespace BnnyMenu::Features
{
	// The model is a name, not an index, so the command survives a build change.
	// Anything IS_MODEL_A_VEHICLE accepts works; "adder" resolves through Joaat.
	static StringCommand _GiveVehicleModel{"givevehmodel", "Vehicle", "Vehicle model name to give. Example: adder, zentorno, oppressor2.", "adder"};
	static BoolCommand _GiveVehicleMaxed{"givevehmaxed", "Fully Upgraded", "Apply the best mods before handing the vehicle over.", true};
	static BoolCommand _GiveVehicleSeat{"givevehseat", "Put Player In", "Move the player into the driver seat before handing it over.", true};

	class GiveVehicle : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!player.IsValid())
				return;

			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Give Vehicle", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			auto ped = player.GetPed();
			if (!ped)
			{
				Notifications::Show("Give Vehicle", "The player has no ped.", NotificationType::Error);
				return;
			}

			const std::string modelName = _GiveVehicleModel.GetString();
			const auto model            = Joaat(modelName);

			if (!STREAMING::IS_MODEL_VALID(model) || !STREAMING::IS_MODEL_A_VEHICLE(model))
			{
				Notifications::Show("Give Vehicle", "Unknown vehicle model: " + modelName, NotificationType::Error);
				return;
			}

			if (!IsVehicleModelValidForPersonalVehicle(model))
			{
				Notifications::Show("Give Vehicle",
				    modelName + " cannot be stored as a personal vehicle by the game's own check.",
				    NotificationType::Error);
				return;
			}

			// Spawn at the target, not at us: the handover happens where they stand.
			auto veh = Vehicle::Create(model,
			                           Vehicle::GetSpawnLocRelToPed(ped.GetHandle(), model),
			                           ped.GetHeading());
			if (!veh)
			{
				Notifications::Show("Give Vehicle", "The vehicle could not be created.", NotificationType::Error);
				return;
			}

			if (_GiveVehicleMaxed.GetState())
				veh.Upgrade();

			// The same purchase state the owned gift writes: owned-by-player
			// set, stolen and hotwire cleared. It rides the game-state sync
			// node to the target.
			ApplyGiftOwnershipFlags(veh);

			// Script-host the car so the ambient pop cycle cannot cull it while
			// the recipient makes their way over.
			ENTITY::SET_ENTITY_AS_MISSION_ENTITY(veh.GetHandle(), true, true);

			// The garage script reads these decorators, not the net owner: they
			// name the recipient as the owner of the car. A decorator write only
			// replicates from the client that created the entity, so it goes
			// here, on the spawn, before the handover moves the object.
			if (!MarkVehicleAsGifted(veh, player))
			{
				Notifications::Show("Give Vehicle", "The vehicle could not be marked for the player.", NotificationType::Error);
				veh.Delete();
				return;
			}

			const auto handover = HandOverVehicle(player, ped, veh, _GiveVehicleSeat.GetState());
			if (handover == HandoverState::NotNetworked)
			{
				Notifications::Show("Give Vehicle", "The vehicle did not network. Try again after respawning.", NotificationType::Error);
				if (veh)
					veh.Delete();
				return;
			}

			if (handover == HandoverState::OwnerStayed)
			{
				Notifications::Show("Give Vehicle", "The handover did not land; the car is still yours. Get closer to the player and run it again.", NotificationType::Error);
				if (veh)
					veh.Delete();
				return;
			}

			if (handover == HandoverState::NotSeated)
			{
				Notifications::Show("Give Vehicle",
				    std::string("The car is beside ") + player.GetName() + ". They have to get in first; run it again once they are seated.",
				    NotificationType::Warning);
				if (veh)
					veh.Delete();
				return;
			}

			const char* gxt     = VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(model);
			std::string display = HUD::GET_FILENAME_FOR_AUDIO_CONVERSATION(gxt);
			if (display == "NULL")
				display = gxt;

			NotifyGiftedVehicle(player, display);

			// The recipient's own client writes the garage entry. A menu
			// recipient can run Claim Gifted Car for the reward transaction;
			// a stock recipient uses the garage store, and a purchase-gated
			// model goes through the meet purchase or the Gift Owned Vehicle
			// tag route (this command does not write the tag).
			const bool gated = IsPurchaseGatedVehicleModel(model);
			Notifications::Show("Give Vehicle",
			    display + " is " + player.GetName() + "'s car for this session. "
			        + (gated ? "This model is purchase-gated for a garage store: use Stage At Meet and have them buy it at the LS Car Meet, or use Gift Owned Vehicle so the Player_Vehicle tag goes on and they store it from inside a normal garage."
			                 : "Have them drive it into a normal garage with a free slot and replace a car.")
			        + " A recipient running this menu can instead run Claim Gifted Car on their own client.",
			    NotificationType::Info,
			    15000);
		}
	};

	static GiveVehicle _GiveVehicle{"givevehicle", "Give Vehicle", "Spawns the chosen car beside the player and moves the net object to them so it is theirs for the session. They keep it permanently by running Claim Gifted Car on their own client."};
}
