#include "game/commands/PlayerCommand.hpp"
#include "GiftVehicleReward.hpp"
#include "HandOver.hpp"
#include "GiftClaim.hpp"
#include "core/commands/BoolCommand.hpp"
#include "core/commands/Commands.hpp"
#include "core/commands/StringCommand.hpp"
#include "core/backend/ScriptMgr.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/Self.hpp"
#include "game/features/vehicle/GarageStoreRules.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Vehicle.hpp"
#include "game/pointers/Pointers.hpp"

#include <cctype>

namespace BnnyMenu::Features
{
	// Plate is the only per-gift value the operator types, so it gets its own
	// command. Eight characters, upper case, the same alphabet the plate
	// renderer accepts.
	static StringCommand _GiftPlate{"giftvehplate", "Plate", "Plate text on the gifted car. Eight characters, A-Z 0-9.", "GIFT"};

	// A stock recipient runs no menu, so it cannot read the claim event. The
	// toggle skips the event and leaves the car to the recipient's own garage
	// transaction; the mark and the handover are unchanged.
	static BoolCommand _GiftStockTarget{"givevehstock", "Stock Target", "Gift to a player who does not run this menu. Skips the menu-to-menu claim event; the car is marked and handed over so the recipient's own client can store it from any garage."};

	// func_1325 skips the purchase list only when Player_Vehicle names the
	// driver, and func_1400 refuses a tagged car unless the active-PV check is
	// early-outed. The tag is therefore a per-garage switch: it opens gated
	// models at a door that falls inside the property early-out and refuses
	// the store at a door that does not.
	static BoolCommand _GiftTag{"giftvehtag", "Tag As Their PV", "Also writes Player_Vehicle for the recipient. Skips the garage purchase list when the active-PV check is early-outed; refuses the store otherwise. Test on the garage in use before using it on a gated model."};

	static std::string SanitizePlate(std::string plate)
	{
		std::string out;
		out.reserve(8);

		for (char c : plate)
		{
			c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
			if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ')
				out.push_back(c);

			if (out.size() == 8)
				break;
		}

		return out.empty() ? "GIFT" : out;
	}

	class GiftOwnedVehicle : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			if (!player.IsValid())
				return;

			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Gift Vehicle", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			auto ped = player.GetPed();
			if (!ped)
			{
				Notifications::Show("Gift Vehicle", "The player has no ped.", NotificationType::Error);
				return;
			}

			// The picker in the Gift category writes givevehmodel. Reuse it so
			// the operator selects a car once for both handover commands.
			auto modelCmd = Commands::GetCommand<StringCommand>("givevehmodel"_J);
			if (!modelCmd)
			{
				Notifications::Show("Gift Vehicle", "No vehicle model selected.", NotificationType::Error);
				return;
			}

			const std::string modelName = modelCmd->GetString();
			const auto model            = Joaat(modelName);

			if (!STREAMING::IS_MODEL_VALID(model) || !STREAMING::IS_MODEL_A_VEHICLE(model))
			{
				Notifications::Show("Gift Vehicle", "Unknown vehicle model: " + modelName, NotificationType::Error);
				return;
			}

			// The same filter the garage runs before it offers a slot. The
			// blacklist and the class check answer here, before the car is
			// spawned and before the recipient drives anywhere.
			if (!IsVehicleModelValidForPersonalVehicle(model))
			{
				Notifications::Show("Gift Vehicle",
				    modelName + " cannot be stored as a personal vehicle by the game's own check.",
				    NotificationType::Error);
				return;
			}

			const bool stock = _GiftStockTarget.GetState();
			const bool gated = IsPurchaseGatedVehicleModel(model);

			// func_1325 stores a purchase-gated model only when Player_Vehicle
			// names the driver (`flag`). func_1400 refuses that tag unless the
			// driver is inside a property: func_1404() reads
			// Global_2658296[PLAYER_ID].f_325.f_8, which is set for the whole
			// garage interior, so the tag is accepted from the moment the door
			// opens. A stock recipient driving into their own garage is inside
			// the property, and the tag is the route, not a refusal. Write it
			// for a stock target on a gated model instead of sending the gift
			// to the meet.
			const bool tag = _GiftTag.GetState() || (stock && gated);

			if (stock && gated)
			{
				Notifications::Show("Gift Vehicle",
				    modelName + " is purchase-gated. The car carries " + player.GetName() + "'s Player_Vehicle tag, so their own garage accepts it from inside the property: have them drive to a normal garage and wait for the door to open before storing. If that garage refuses, stage the car at the LS Car Meet with Stage At Meet and have them buy it there.",
				    NotificationType::Info,
				    15000);
			}
			else if (gated && !stock)
			{
				Notifications::Show("Gift Vehicle",
				    modelName + " is purchase-gated for a garage store. The claim on their client runs the vehicle reward transaction, which does not pass through that gate.",
				    NotificationType::Info);
			}

			auto veh = Vehicle::Create(model,
			                           Vehicle::GetSpawnLocRelToPed(ped.GetHandle(), model),
			                           ped.GetHeading());
			if (!veh)
			{
				Notifications::Show("Gift Vehicle", "The vehicle could not be created.", NotificationType::Error);
				return;
			}

			if (auto maxed = Commands::GetCommand<BoolCommand>("givevehmaxed"_J); maxed && maxed->GetState())
				veh.Upgrade();

			const int handle = veh.GetHandle();

			// The purchase state the grant transaction would leave behind:
			// owned-by-player set, stolen and hotwire cleared, clean.
			ApplyGiftOwnershipFlags(veh);

			VEHICLE::SET_VEHICLE_NUMBER_PLATE_TEXT(handle, SanitizePlate(_GiftPlate.GetString()).c_str());
			VEHICLE::SET_VEHICLE_NUMBER_PLATE_TEXT_INDEX(handle, 0);

			// Script-host the car so the ambient pop cycle cannot cull it while
			// the recipient makes their way to it.
			ENTITY::SET_ENTITY_AS_MISSION_ENTITY(handle, true, true);

			// The garage script reads these decorators, not the net owner. The
			// mark clears the veto bits and names the recipient as the last
			// person who modded the car; Player_Vehicle is written only when
			// the tag switch is on, because func_1400 refuses a tagged car
			// that is not the driver's active PV entity.
			if (!MarkVehicleAsGifted(veh, player, tag))
			{
				Notifications::Show("Gift Vehicle", "The vehicle could not be marked for the player.", NotificationType::Error);
				veh.Delete();
				return;
			}

			// The seat write is the only step that needs control; the helper
			// settles it. The local self-gift needs the ped inside before the
			// reward transaction starts, so it always seats.
			const bool self = player.GetId() == Self::GetPlayer().GetId();
			bool seat       = self;

			if (auto seatCmd = Commands::GetCommand<BoolCommand>("givevehseat"_J); seatCmd && seatCmd->GetState())
				seat = true;

			const auto handover = HandOverVehicle(player, ped, veh, seat);
			if (handover == HandoverState::NotNetworked)
			{
				Notifications::Show("Gift Vehicle", "The vehicle did not network. Try again after respawning.", NotificationType::Error);
				if (veh)
					veh.Delete();
				return;
			}

			if (handover == HandoverState::OwnerStayed)
			{
				Notifications::Show("Gift Vehicle",
				    "The handover did not land; the car is still yours. Get closer to " + std::string(player.GetName()) + " and run the gift again.",
				    NotificationType::Error);
				if (veh)
					veh.Delete();
				return;
			}

			// The object is not moved while the recipient is on foot: their
			// client tags the car as theirs when it takes control, and the
			// garage reads that tag. A fresh car is spawned on the next run.
			if (handover == HandoverState::NotSeated)
			{
				Notifications::Show("Gift Vehicle",
				    std::string("The car is beside ") + player.GetName() + ". They have to get in first; run the gift again once they are seated.",
				    NotificationType::Warning);
				if (veh)
					veh.Delete();
				return;
			}

			// A gift to the local player can be made permanent here: the game's
			// own reward transaction writes the saved-vehicle entry and opens the
			// garage picker. A raw MPSV write is ignored by the garage script and
			// leaves the car reading as "purchase required".
			if (player.GetId() == Self::GetPlayer().GetId())
			{
				if (!PED::IS_PED_IN_VEHICLE(ped.GetHandle(), handle, false))
				{
					PED::SET_PED_INTO_VEHICLE(ped.GetHandle(), handle, -1);
					ScriptMgr::Yield(200ms);
				}

				GiftVehicleReward::SetShouldRunScript(true);
				Notifications::Show("Gift Vehicle",
				                    "Reward transaction requested. Stay in the car and confirm the garage save.",
				                    NotificationType::Info);
				return;
			}

			const char* gxt     = VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(model);
			std::string display = HUD::GET_FILENAME_FOR_AUDIO_CONVERSATION(gxt);
			if (display == "NULL")
				display = gxt;

			// The owner id now reads the target, so the object moved. The garage
			// entry is written by the recipient's client when they store the car;
			// no sender can write MPSV over the network. The chat line names the
			// one action that keeps it.
			NotifyGiftedVehicle(player, display);

			// Same build on the other side: the event asks their client to open
			// its own reward transaction. Accepted only with Accept Remote Gifts
			// on, from this peer, and for the net id of the car they sit in.
			// A stock target has no handler; skip the packet.
			if (!stock)
				SendRemoteGiftClaim(player, veh);

			// A stock client cannot run the reward transaction, so their own
			// client writes the entry. An ungated model goes through the garage
			// replace flow; a gated model only through the meet purchase, which
			// is a purchase transaction and never reaches func_1325.
			Notifications::Show("Gift Vehicle",
			                    stock ? (gated ? display + " is " + player.GetName() + "'s car for this session. It carries their Player_Vehicle tag: have them drive into a normal garage and store it from inside the property once the door opens. If that garage refuses, bring it to the LS Car Meet with Stage At Meet and Give Cash so they can buy it."
			                                   : display + " is " + player.GetName() + "'s car for this session. Have them drive it into a normal garage with a free slot and replace a car; that store writes their own entry.")
			                          : display + " is " + player.GetName() + "'s car for this session. With Accept Remote Gifts on, the reward transaction opened on their client; otherwise they drive it into a garage with a free slot and replace a car.",
			                    NotificationType::Info,
			                    15000);
		}
	};

	static GiftOwnedVehicle _GiftOwnedVehicle{"giftowned", "Gift Owned Vehicle", "Spawns the chosen car beside the target, seats them, and moves the net object to them so it is theirs for the session. A stock recipient keeps it by driving into a garage with a free slot and replacing a car; a recipient running this menu can claim it through the reward transaction instead."};

	// The meet path. The meet offers the purchase on a car that reads as
	// another player's personal vehicle, and the tag has to name the seller,
	// not the buyer: func_1400 refuses the tag on a store, but the meet is a
	// purchase and never runs the store gate. The car stays with the seller;
	// the buyer's own transaction writes their entry.
	class StageAtMeet : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Stage At Meet", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			auto modelCmd = Commands::GetCommand<StringCommand>("givevehmodel"_J);
			if (!modelCmd)
			{
				Notifications::Show("Stage At Meet", "No vehicle model selected.", NotificationType::Error);
				return;
			}

			const std::string modelName = modelCmd->GetString();
			const auto model            = Joaat(modelName);

			if (!STREAMING::IS_MODEL_VALID(model) || !STREAMING::IS_MODEL_A_VEHICLE(model))
			{
				Notifications::Show("Stage At Meet", "Unknown vehicle model: " + modelName, NotificationType::Error);
				return;
			}

			auto ped = Self::GetPed();
			auto veh = Vehicle::Create(model,
			                           Vehicle::GetSpawnLocRelToPed(ped.GetHandle(), model),
			                           ped.GetHeading());
			if (!veh)
			{
				Notifications::Show("Stage At Meet", "The vehicle could not be created.", NotificationType::Error);
				return;
			}

			if (auto maxed = Commands::GetCommand<BoolCommand>("givevehmaxed"_J); maxed && maxed->GetState())
				veh.Upgrade();

			ApplyGiftOwnershipFlags(veh);

			const int handle = veh.GetHandle();
			VEHICLE::SET_VEHICLE_NUMBER_PLATE_TEXT(handle, SanitizePlate(_GiftPlate.GetString()).c_str());
			VEHICLE::SET_VEHICLE_NUMBER_PLATE_TEXT_INDEX(handle, 0);
			ENTITY::SET_ENTITY_AS_MISSION_ENTITY(handle, true, true);
			PED::SET_PED_INTO_VEHICLE(ped.GetHandle(), handle, -1);

			if (!MarkVehicleAsGifted(veh, Self::GetPlayer(), true))
			{
				Notifications::Show("Stage At Meet", "The vehicle could not be tagged as your PV.", NotificationType::Error);
				return;
			}

			const char* gxt     = VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(model);
			std::string display = HUD::GET_FILENAME_FOR_AUDIO_CONVERSATION(gxt);
			if (display == "NULL")
				display = gxt;

			Notifications::Show("Stage At Meet",
			    display + " is tagged as your PV. Drive into the LS Car Meet. The buyer walks up to the car and purchases it; the price is the car's value.",
			    NotificationType::Info,
			    15000);
		}
	};

	static StageAtMeet _StageAtMeet{"meetstage", "Stage At Meet", "Spawns the selected gift model beside you, seats you, and tags it as your personal vehicle so the LS Car Meet offers it for purchase to other players."};
}
