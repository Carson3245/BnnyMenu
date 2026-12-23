#include "HandOver.hpp"

#include "core/backend/ScriptMgr.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Packet.hpp"
#include "game/gta/ScriptFunction.hpp"
#include "game/gta/Scripts.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/rlGamerInfo.hpp"

#include <cstdio>

namespace BnnyMenu::Features
{
	// freemode's PV filter. The Enhanced build carries the function at the
	// prologue pattern 2D 01 03 00 00; the legacy 5D ? ? ? call-site pattern
	// used by the old BnnyMenu does not resolve here and left the call reading
	// an uninitialised return.
	bool IsVehicleModelValidForPersonalVehicle(std::uint32_t model)
	{
		static const char* kPattern = "2D 01 03 00 00 38 00 5D ? ? ? 56 ? ? 72 2E 01 01 38 00 28";

		auto program = Scripts::FindScriptProgram("freemode"_J);
		if (!program)
			return true;

		ScriptPointer probe("IsVehicleValidForPV", kPattern);
		if (!probe.Scan(program).As<std::uint32_t>())
			return true;

		static ScriptFunction isVehicleValidForPV("freemode"_J, ScriptPointer("IsVehicleValidForPV", kPattern));
		return isVehicleValidForPV.Call<bool>(static_cast<int>(model));
	}

	// The purchase state a site-bought car carries. has_been_owned_by_player and
	// the stolen/hotwire flags live in the vehicle game-state node, so they go
	// out with the object when it migrates.
	void ApplyGiftOwnershipFlags(Vehicle veh)
	{
		if (!veh)
			return;

		const int handle = veh.GetHandle();

		VEHICLE::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER(handle, true);
		VEHICLE::SET_VEHICLE_CAN_SAVE_IN_GARAGE(handle, true);
		VEHICLE::SET_VEHICLE_IS_STOLEN(handle, false);
		VEHICLE::SET_VEHICLE_NEEDS_TO_BE_HOTWIRED(handle, false);
		VEHICLE::SET_VEHICLE_IS_WANTED(handle, false);
		VEHICLE::SET_VEHICLE_DIRT_LEVEL(handle, 0.0f);
	}

	// The garage entry check reads decorators, not the net object owner, and
	// three of them veto a gifted car:
	//
	// - Player_Vehicle must stay absent. func_1400 (am_mp_*_garage) treats a
	//   tag naming the local player as a claim to be their active personal
	//   vehicle; when the entity is not Global_2733326.f_301 and its model is
	//   not the one in their active PV slot, the check returns true and the
	//   store is refused. The tag cannot describe a car the recipient's save
	//   has never seen, so the car goes in untagged through the replace-a-
	//   vehicle path instead.
	// - Veh_Modded_By_Player must name the recipient. A tag naming anyone else
	//   sets flag2 in func_1325 and the door is refused with "another player's
	//   Personal Vehicle".
	// - Not_Allow_As_Saved_Veh must read 0, and MPBitset bits 19 and 20 must
	//   be clear. Bit 20 is the hard block func_1293 tests; bit 19 is flag3 in
	//   func_1325.
	//
	// The purchase list (func_1327) is the remaining gate. It is skipped only
	// when the driver's own Player_Vehicle tag names them (`flag` in
	// func_1325). That tag also trips func_1400, which refuses a tagged car
	// that is not the driver's active PV entity; func_1400 is skipped while
	// the player is in a property. tag_as_pv writes the tag so the door can be
	// tested per garage; the default leaves it absent.
	//
	// The purchase-state flags are set with the car (ApplyGiftOwnershipFlags),
	// so the garage sees the same owned/stolen/hotwire state a bought car has.
	bool MarkVehicleAsGifted(Vehicle veh, Player player, bool tag_as_pv)
	{
		if (!veh || !player.IsValid())
			return false;

		const int handle = veh.GetHandle();
		const int owner  = static_cast<int>(NETWORK::NETWORK_HASH_FROM_PLAYER_HANDLE(player.GetId()));

		DECORATOR::DECOR_REGISTER("Veh_Modded_By_Player", 3);
		DECORATOR::DECOR_REGISTER("Not_Allow_As_Saved_Veh", 3);
		DECORATOR::DECOR_REGISTER("MPBitset", 3);

		DECORATOR::DECOR_SET_INT(handle, "Veh_Modded_By_Player", owner);
		DECORATOR::DECOR_SET_INT(handle, "Not_Allow_As_Saved_Veh", 0);

		if (tag_as_pv)
		{
			DECORATOR::DECOR_REGISTER("Player_Vehicle", 3);
			DECORATOR::DECOR_SET_INT(handle, "Player_Vehicle", owner);
		}

		int bitset = DECORATOR::DECOR_EXIST_ON(handle, "MPBitset") ? DECORATOR::DECOR_GET_INT(handle, "MPBitset") : 0;
		bitset |= (1 << 3);    // MP_DECORATOR_BS_INSURED_VEHICLE
		bitset &= ~(1 << 19);  // func_1325 flag3
		bitset &= ~(1 << 20);  // func_1293 hard block
		DECORATOR::DECOR_SET_INT(handle, "MPBitset", bitset);

		VEHICLE::SET_VEHICLE_DOORS_LOCKED_FOR_ALL_PLAYERS(handle, true);
		VEHICLE::SET_VEHICLE_DOORS_LOCKED_FOR_PLAYER(handle, player.GetId(), false);

		return DECORATOR::DECOR_GET_INT(handle, "Veh_Modded_By_Player") == owner;
	}

	HandoverState HandOverVehicle(Player player, Ped ped, Vehicle veh, bool seat_player)
	{
		if (!veh)
			return HandoverState::NotNetworked;

		// One push. The migration below is a network message to the target's
		// machine, not a write into its memory, so it does not wait for the
		// clone to finish streaming in — upstream's remote teleport migrates
		// at a 20 ms cadence on the same primitive.
		veh.ForceSync(&player);
		ScriptMgr::Yield(50ms);

		if (!veh.IsValid() || !veh.IsNetworked())
			return HandoverState::NotNetworked;

		const int target = player.GetId();

		// Seat write. A remote ped belongs to its own client, so a local
		// SET_PED_INTO_VEHICLE on that clone is overwritten at once. The seat
		// goes out in the vehicle's proximity migration node, keyed to the
		// recipient, and their own client applies it.
		bool seated = false;
		if (seat_player && ped)
			seated = player.PutInVehicle(veh);

		if (!veh.IsValid())
			return HandoverState::NotNetworked;

		// Ownership transfer. Type 3 is the migration type upstream BnnyMenu
		// uses for cross-player vehicle handovers. The push is sent here, applied
		// on the recipient's machine, and read back here: the net object carries
		// one owner id, so a match is the proof that the transfer landed. The
		// known gifting flow pushes until it reads success, because a single
		// packet can be dropped while the clone is still streaming in.
		auto object = veh.GetNetworkObject();
		if (!object)
			return HandoverState::NotNetworked;

		// The flow that players report as working puts the recipient in the car
		// first: their own client tags the vehicle as theirs when it takes
		// control, and the garage reads that tag. The object is not pushed
		// while they are on foot — a car migrated to a player outside it is a
		// car their garage has never seen as theirs.
		const bool remote = target != Self::GetPlayer().GetId();

		if (!seated && remote && ped)
		{
			for (int i = 0; i < 16 && veh.IsValid() && player.IsValid(); i++)
			{
				if (PED::IS_PED_IN_VEHICLE(ped.GetHandle(), veh.GetHandle(), false))
					break;

				ScriptMgr::Yield(500ms);
			}
		}

		if (remote && !PED::IS_PED_IN_VEHICLE(ped.GetHandle(), veh.GetHandle(), false))
			return HandoverState::NotSeated;

		for (int attempt = 0; attempt < 5; attempt++)
		{
			// The seat write can hand ownership over already; only push while
			// this client still owns the object.
			if (veh.IsValid() && veh.HasControl())
				Pointers.MigrateObject(player.GetHandle(), object, 3);

			for (int wait = 0; wait < 20; wait++)
			{
				if (!veh.IsValid() || !veh.IsNetworked())
					return HandoverState::NotNetworked;

				if (veh.GetOwner() == target)
					return HandoverState::OwnerMoved;

				if (!player.IsValid())
					return HandoverState::OwnerStayed;

				ScriptMgr::Yield(50ms);
			}
		}

		return veh.IsValid() && veh.IsNetworked() ? HandoverState::OwnerStayed
		                                          : HandoverState::NotNetworked;
	}

	void NotifyGiftedVehicle(Player player, const std::string& car_name)
	{
		auto self = Self::GetPlayer();
		if (!player.IsValid() || !self.IsValid() || !self.GetGamerInfo())
			return;

		char text[256]{};
		std::snprintf(text, sizeof(text),
		    "VEHICLE: %s gifted you a %s. Get in, store it in a normal garage (not a business garage) and replace a car you do not need.",
		    self.GetName(), car_name.c_str());

		// The same TextMessage packet the chat command builds, addressed to the
		// recipient's message id only.
		static const GUID guid = {0xa88961c7, 0xb4c8, 0x4a16, {0xa6, 0x48, 0xac, 0x2d, 0x8c, 0x93, 0x0, 0xdb}};
		char guid_str[40]{};
		std::snprintf(guid_str, sizeof(guid_str), "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
		    guid.Data1, guid.Data2, guid.Data3,
		    guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
		    guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);

		Packet pkt;
		pkt.WriteMessageHeader(rage::netMessage::Type::TextMessage);
		pkt.GetBuffer().WriteString(text, sizeof(text));
		pkt.GetBuffer().WriteString(guid_str, sizeof(guid_str));
		self.GetGamerInfo()->m_GamerHandle.Serialize(pkt);
		pkt.GetBuffer().Write<bool>(false, 1); // not a team message
		pkt.Send(player.GetMessageId());
	}
}
