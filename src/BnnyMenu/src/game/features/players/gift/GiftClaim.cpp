#include "GiftClaim.hpp"

#include "core/commands/BoolCommand.hpp"
#include "core/commands/Command.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/Self.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "HandOver.hpp"
#include "GiftVehicleReward.hpp"
#include "game/features/vehicle/GarageStoreRules.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Scripts.hpp"
#include "game/gta/ScriptFunction.hpp"
#include "game/gta/Vehicle.hpp"
#include "game/pointers/Pointers.hpp"

#include <cstdio>

namespace BnnyMenu::Features
{
	// Receiver-side opt-in, off until the operator turns it on. The claim
	// opens this client's own reward transaction, so the door starts closed.
	static BoolCommand _AcceptRemoteGifts{"acceptgifts", "Accept Remote Gifts", "Lets a player running this menu send you a vehicle claim or an RP gift. A vehicle claim only opens on the car you are sitting in; RP is applied on this client."};

	bool AcceptsRemoteGifts()
	{
		return _AcceptRemoteGifts.GetState();
	}

	// The garage script reads these tags, not the net object owner. A gift is
	// accepted only when the recipient's own client reads the values the
	// sender wrote, so this prints that read. A refused save then points at a
	// tag instead of a guess.
	static void ReadGiftTags(Vehicle veh, std::string& tags, bool& owned_by_me, bool& unclaimed)
	{
		// Registration is per client; the sender's registration does not
		// travel with the decorator, so register here before reading.
		DECORATOR::DECOR_REGISTER("Player_Vehicle", 3);
		DECORATOR::DECOR_REGISTER("Veh_Modded_By_Player", 3);
		DECORATOR::DECOR_REGISTER("Previous_Owner", 3);
		DECORATOR::DECOR_REGISTER("Not_Allow_As_Saved_Veh", 3);
		DECORATOR::DECOR_REGISTER("MPBitset", 3);

		const int handle = veh.GetHandle();
		const int me     = static_cast<int>(NETWORK::NETWORK_HASH_FROM_PLAYER_HANDLE(PLAYER::PLAYER_ID()));

		const int owner    = DECORATOR::DECOR_EXIST_ON(handle, "Player_Vehicle") ? DECORATOR::DECOR_GET_INT(handle, "Player_Vehicle") : 0;
		const int modded   = DECORATOR::DECOR_EXIST_ON(handle, "Veh_Modded_By_Player") ? DECORATOR::DECOR_GET_INT(handle, "Veh_Modded_By_Player") : 0;
		const int previous = DECORATOR::DECOR_EXIST_ON(handle, "Previous_Owner") ? DECORATOR::DECOR_GET_INT(handle, "Previous_Owner") : 0;
		const int blocked  = DECORATOR::DECOR_EXIST_ON(handle, "Not_Allow_As_Saved_Veh") ? DECORATOR::DECOR_GET_INT(handle, "Not_Allow_As_Saved_Veh") : 0;
		const int bits     = DECORATOR::DECOR_EXIST_ON(handle, "MPBitset") ? DECORATOR::DECOR_GET_INT(handle, "MPBitset") : 0;

		// The current gift path leaves Player_Vehicle absent on purpose; the
		// garage's active-PV check refuse a tag that does not match the car in
		// the recipient's saved slot. Veh_Modded_By_Player names the recipient.
		owned_by_me = modded == me || owner == me;
		unclaimed   = owner == -1 || owner == 0;

		char text[256]{};
		std::snprintf(text, sizeof(text),
		    "Player_Vehicle %s, modded-by %s, previous %s, blocked %s, MPBitset 0x%X",
		    owner == me ? "you" : (owner ? "set to another player" : "absent"),
		    modded == me ? "you" : (modded ? "another player" : "nobody"),
		    previous ? (previous == me ? "you" : "another player") : "nobody",
		    blocked ? "yes" : "no",
		    bits);
		tags = text;
	}

	// Runs on the recipient's machine: it reads the tags their own game sees
	// on the car they sit in, and the model check the garage script uses.
	class GiftCheck : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Gift Check", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			auto veh = Self::GetVehicle();
			if (!veh.IsValid())
			{
				Notifications::Show("Gift Check", "Get in the gifted car first.", NotificationType::Error);
				return;
			}

			std::string tags;
			bool owned     = false;
			bool unclaimed = false;
			ReadGiftTags(veh, tags, owned, unclaimed);

			const bool saveable = IsVehicleModelValidForPersonalVehicle(veh.GetModel());
			const bool gated    = IsPurchaseGatedVehicleModel(veh.GetModel());

			LOG(INFO) << "Gift Check: " << tags << ", model valid for a personal vehicle "
			          << (saveable ? "yes" : "no") << ", purchase-gated " << (gated ? "yes" : "no");

			Notifications::Show("Gift Check",
			    tags + ". Model valid for a personal vehicle: " + (saveable ? "yes" : "no")
			        + ". Purchase-gated for a garage store: " + (gated ? "yes" : "no") + ". "
			        + (owned ? "The car is marked for you. Use Claim Gifted Car."
			                 : unclaimed ? "The car is untagged for the stock garage replace path; drive it into a garage with a free slot and replace a car."
			                             : "The tags name another player. Your client did not receive the gift marks."),
			    owned ? NotificationType::Success : NotificationType::Warning,
			    15000);
		}
	};

	// Runs on the recipient's machine. The game's own reward transaction is
	// the only writer of a garage entry, so the claim starts that script with
	// the gifted car already under the player.
	class ClaimGiftedVehicle : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Claim Gifted Car", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			if (!Self::GetVehicle().IsValid())
			{
				Notifications::Show("Claim Gifted Car", "Get in the gifted car first.", NotificationType::Error);
				return;
			}

			GiftVehicleReward::SetShouldRunScript(true);
			Notifications::Show("Claim Gifted Car",
			    "The game's vehicle reward opened. Stay in the car and pick a normal garage slot.",
			    NotificationType::Info,
			    15000);
		}
	};

	static GiftCheck _GiftCheck{"giftcheck", "Gift Check", "Reads the gift tags on the car you are in and reports what your own game sees. Get in the gifted car first."};
	static ClaimGiftedVehicle _ClaimGifted{"claimgifted", "Claim Gifted Car", "Starts the game's own vehicle reward for the car you are in, so your own client writes the garage entry. Get in the gifted car first."};

	// The purchase-list bypass, tested solo. func_1325 skips func_1327 when
	// Player_Vehicle names the driver; func_1400 refuses the tag unless the
	// active-PV check is early-outed. This writes the tag on the car under the
	// local player so the door can be tried without a second account: spawn a
	// gated model, tag it, drive into a garage with a free slot. The store
	// opening means the early-out fires at that door and the tag is the route.
	class TagCurrentAsPv : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			if (!*Pointers.IsSessionStarted)
			{
				Notifications::Show("Tag As PV", "Join GTA Online first.", NotificationType::Error);
				return;
			}

			auto veh = Self::GetVehicle();
			if (!veh.IsValid())
			{
				Notifications::Show("Tag As PV", "Get in the car first.", NotificationType::Error);
				return;
			}

			if (!MarkVehicleAsGifted(veh, Self::GetPlayer(), true))
			{
				Notifications::Show("Tag As PV", "The tag did not read back.", NotificationType::Error);
				return;
			}

			Notifications::Show("Tag As PV",
			    IsPurchaseGatedVehicleModel(veh.GetModel())
			        ? "Tagged. This model is on the purchase list; drive into a normal garage with a free slot. If the store opens, the tag is the bypass."
			        : "Tagged. This model is not on the purchase list; the store is expected to open.",
			    NotificationType::Info,
			    15000);
		}
	};

	static TagCurrentAsPv _TagCurrent{"tagpv", "Tag Car As My PV", "Writes Player_Vehicle and Veh_Modded_By_Player for the car you are in and clears the garage veto bits, so the purchase-list bypass can be tested on your own garage door."};

	// Runs on the receiving client, from the scripted-game-event hook. The net
	// layer already named the peer in `sender`; the payload has to agree with
	// it, so one client cannot fire the claim under another player's name.
	bool HandleRemoteGiftClaim(Player sender, SCRIPT_EVENT_GIFT_CLAIM* event)
	{
		if (!event || event->Magic != kGiftClaimMagic)
			return false;

		if (event->Sender != sender.GetId())
			return false;

		if (!AcceptsRemoteGifts() || !*Pointers.IsSessionStarted)
			return false;

		auto veh = Self::GetVehicle();
		if (!veh.IsValid())
			return false;

		// The claim opens only on the car the sender marked. A stale id, or a
		// packet aimed at a car the receiver is not sitting in, dies here;
		// the reward script reads the seat, not the packet, for the model.
		if (event->NetId <= 0 || NETWORK::NETWORK_GET_NETWORK_ID_FROM_ENTITY(veh.GetHandle()) != event->NetId)
			return false;

		if (!PED::IS_PED_IN_VEHICLE(Self::GetPed().GetHandle(), veh.GetHandle(), false))
			return false;

		const char* gxt     = VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(veh.GetModel());
		std::string display = HUD::GET_FILENAME_FOR_AUDIO_CONVERSATION(gxt);
		if (display == "NULL")
			display = gxt;

		GiftVehicleReward::SetShouldRunScript(true);
		Notifications::Show("Gift Received",
		    std::string(sender.GetName()) + " sent you " + display + ". The reward opened on your client; stay in the car and pick a garage slot.",
		    NotificationType::Success,
		    15000);
		return true;
	}

	// Runs on the sending client. One event, one recipient. The receiver
	// decides: with Accept Remote Gifts off, or with no matching seat, the
	// packet is dropped and nothing local changes.
	void SendRemoteGiftClaim(Player target, Vehicle veh)
	{
		if (!target.IsValid() || target.IsLocal())
			return;

		if (!veh.IsValid())
			return;

		const int netId = NETWORK::NETWORK_GET_NETWORK_ID_FROM_ENTITY(veh.GetHandle());
		if (netId <= 0)
			return;

		SCRIPT_EVENT_GIFT_CLAIM ev{};
		ev.Magic  = kGiftClaimMagic;
		ev.Sender = Self::GetPlayer().GetId();
		ev.NetId  = netId;
		ev.Send(target.GetId());

		LOG(INFO) << "Gift claim sent to " << target.GetName() << " for net id " << netId;
	}
}
