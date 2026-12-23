#include "Player.hpp"

#include "Natives.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/rlGamerInfo.hpp"
#include "types/network/CNetGamePlayer.hpp"

#include "types/script/globals/GPBD_FM.hpp"
#include "core/backend/FiberPool.hpp"
#include "core/backend/ScriptMgr.hpp"
#include "game/backend/NodeHooks.hpp"
#include "game/backend/Players.hpp"
#include "game/gta/Vehicle.hpp"
#include "types/network/sync/nodes/vehicle/CVehicleProximityMigrationDataNode.hpp"
#include "game/backend/Self.hpp"
#include <mutex>

namespace BnnyMenu
{
	Player::Player(uint8_t id)
	{
		m_Handle = Pointers.GetNetPlayerFromPid(id);
	}

	bool Player::IsValid() const
	{
		return m_Handle && m_Handle->IsPhysical() && m_Handle->m_PlayerInfo;
	}

	bool Player::IsLocal() const
	{
		if (!IsValid())
		{
			if (!*Pointers.IsSessionStarted)
				return true;

			return false;
		}

		return m_Handle->IsLocal();
	}

	int Player::GetId() const
	{
		if (!IsValid())
		{
			if (!*Pointers.IsSessionStarted)
				return 0;

			return 255;
		}

		return m_Handle->m_PlayerIndex;
	}

	const char* Player::GetName()
	{
		if (!IsValid())
		{
			return "Invalid";
		}

		return m_Handle->GetName();
	}

	CNetGamePlayer* Player::GetHandle()
	{
		return m_Handle;
	}

	rage::rlGamerInfo* Player::GetGamerInfo()
	{
		if (!IsValid())
			return nullptr;

		return m_Handle->GetGamerInfo();
	}

	Ped Player::GetPed()
	{
		if (!IsValid())
			return nullptr;

		return PLAYER::GET_PLAYER_PED_SCRIPT_INDEX(m_Handle->m_PlayerIndex);
		// return m_Handle->m_PlayerInfo->m_Ped;
	}

	bool Player::IsHost()
	{
		if (IsValid())
			return m_Handle->IsHost();

		return false;
	}

#if 0
	bool Player::IsFriend()
	{
		if (!IsValid())
			return false;

		for (int i = 0; i < 250; i++)
		{
			if (!Pointers.FriendRegistry[i])
				break;

			if (Pointers.FriendRegistry[i]->m_RockstarId == GetRID())
				return true;
		}

		return false;
	}
#endif

	uint32_t Player::GetMessageId()
	{
		return m_Handle->m_MessageId;
	}

	uint64_t Player::GetRID()
	{
		if (!IsValid())
			return 0;

		return m_Handle->GetGamerInfo()->m_GamerHandle.m_RockstarId;
	}

	netSocketAddress Player::GetExternalAddress()
	{
		if (!IsValid())
			return {};

		// The last frame this player sent carried the address it came from.
		// The gamer info copy stays unset or at its sentinel when the peer
		// sits behind a relay, so the frame copy is read first.
		if (auto& data = GetData(); data.m_HasAddresses && IsUsableAddress(data.m_ExternalAddress))
			return data.m_ExternalAddress;

		if (auto gamer_info = m_Handle->GetGamerInfo())
			return gamer_info->m_ExternalAddress;

		return {};
	}

	netSocketAddress Player::GetInternalAddress()
	{
		if (!IsValid())
			return {};

		if (auto& data = GetData(); data.m_HasAddresses && IsUsableAddress(data.m_InternalAddress))
			return data.m_InternalAddress;

		if (auto gamer_info = m_Handle->GetGamerInfo())
			return gamer_info->m_InternalAddress;

		return {};
	}

	float Player::GetAverageLatency()
	{
		if (!IsValid())
			return -1.f;

		return NETWORK::NETWORK_GET_AVERAGE_LATENCY(GetId());
	}

	float Player::GetAveragePacketLoss()
	{
		if (!IsValid())
			return -1.f;

		return NETWORK::NETWORK_GET_AVERAGE_PACKET_LOSS(GetId());
	}

	int Player::GetRank()
	{
		if (!IsValid())
			return 0;

		if (auto fm = GPBD_FM::Get())
			return fm->Entries[GetId()].PlayerStats.Rank;

		return 0;
	}

	int Player::GetRP()
	{
		if (!IsValid())
			return 0;

		if (auto fm = GPBD_FM::Get())
			return fm->Entries[GetId()].PlayerStats.RP;

		return 0;
	}

	int Player::GetMoney()
	{
		if (!IsValid())
			return 0;

		if (auto fm = GPBD_FM::Get())
			return fm->Entries[GetId()].PlayerStats.Money;

		return 0;
	}

	int Player::GetWantedLevel()
	{
		return PLAYER::GET_PLAYER_WANTED_LEVEL(GetId());
	}

	void Player::SetWantedLevel(int level)
	{
		PLAYER::SET_PLAYER_WANTED_LEVEL(GetId(), level, false);
		PLAYER::SET_PLAYER_WANTED_LEVEL_NOW(GetId(), false);
	}

	PlayerData& Player::GetData()
	{
		static PlayerData empty_data;
		if (IsValid())
			return Players::GetPlayerData(GetId());
		return empty_data;
	}

	bool Player::IsModder()
	{
		return GetData().m_IsModder;
	}

	void Player::SetVisibleLocally(bool visible)
	{
		if (!IsValid())
			return;

		if (visible)
			NETWORK::SET_PLAYER_VISIBLE_LOCALLY(GetId(), false);
		else
			NETWORK::SET_PLAYER_INVISIBLE_LOCALLY(GetId(), false);
	}

	namespace
	{
		// One write into the vehicle proximity migration node for one recipient.
		// The node carries the vehicle position and the occupant list, so the
		// remote teleport and the remote seat share one hook: NodeHooks keeps
		// one hook per node, and a second registration would replace the first.
		struct RemoteVehicleWrite
		{
			Player m_Player;
			bool m_OverridePosition = false;
			rage::fvector3 m_Position{};
			int m_Seat = -1; // -1 leaves the occupant list alone
		};

		std::unordered_map<std::uint16_t, RemoteVehicleWrite> s_RemoteVehicleWrites{};
		std::mutex s_RemoteVehicleWritesMutex{};

		std::shared_ptr<NodeHooks::Hook> GetRemoteVehicleWriteHook()
		{
			static std::shared_ptr<NodeHooks::Hook> hook = [] {
				auto created = NodeHooks::AddHook(
				    "CVehicleProximityMigrationDataNode",
				    [](rage::netObject* object, Player target) {
					    std::lock_guard lock(s_RemoteVehicleWritesMutex);
					    auto it = s_RemoteVehicleWrites.find(object->m_ObjectId);
					    return it != s_RemoteVehicleWrites.end() && it->second.m_Player == target;
				    },
				    [](rage::netObject* object, Player target, CProjectBaseSyncDataNode* node) {
					    std::lock_guard lock(s_RemoteVehicleWritesMutex);
					    auto it = s_RemoteVehicleWrites.find(object->m_ObjectId);
					    if (it == s_RemoteVehicleWrites.end() || it->second.m_Player != target)
						    return;

					    auto proximity = reinterpret_cast<CVehicleProximityMigrationDataNode*>(node);
					    if (it->second.m_Seat >= 0 && it->second.m_Seat < 16)
					    {
						    if (auto ped = it->second.m_Player.GetPed())
						    {
							    proximity->m_HasOccupants[it->second.m_Seat] = true;
							    proximity->m_Occupants[it->second.m_Seat] = ped.GetNetworkObjectId();
						    }
					    }

					    if (it->second.m_OverridePosition)
					    {
						    proximity->m_OverridePosition = true;
						    proximity->m_Position = it->second.m_Position;
						    proximity->m_VelocityX = 1; // seems to help
						    proximity->m_VelocityY = 1;
						    proximity->m_VelocityZ = 1;
					    }
				    },
				    true,
				    true);

				if (created)
					created->Enable();

				return created;
			}();

			return hook;
		}
	}

	void Player::TeleportTo(const rage::fvector3& coords)
	{
		if (auto ped = GetPed())
		{
			if (ped.HasControl())
			{
				ped.TeleportTo(coords);
				return;
			}

			if (auto vehicle = ped.GetVehicle())
			{
				auto handle = vehicle.GetHandle();
				FiberPool::Push([handle, coords] {
					auto new_veh = Vehicle(handle);
					if (new_veh.RequestControl())
						new_veh.SetPosition(coords);
				});
				return;
			}
		}

		if (!GetRemoteVehicleWriteHook())
			return;

		auto player_id = this->GetId();
		FiberPool::Push([player_id, coords] {
			auto player = Player(player_id);

			if (!player.IsValid())
				return;

			if (auto id = player.GetPed().GetVehicleObjectId())
				Entity::DeleteNetwork(id); // delete so we can tp them on foot

			auto car = Vehicle::Create("rcbandito"_J, player.GetPed().GetPosition());

			if (!car)
				return;

			car.SetVisible(false);
			car.SetFrozen(true);
			car.SetCollision(false);
			car.ForceSync(&player);

			if (!car.IsNetworked())
			{
				LOG(WARNING) << "Player::TeleportTo: spawned vehicle is not networked. Please stop spectating to fix this issue";
				car.Delete();
				return;
			}

			{
				std::lock_guard lock(s_RemoteVehicleWritesMutex);
				RemoteVehicleWrite write{};
				write.m_Player = player;
				write.m_OverridePosition = true;
				write.m_Position = coords;
				write.m_Seat = 0; // the teleport pulls them in through the driver slot
				s_RemoteVehicleWrites[car.GetNetworkObjectId()] = write;
			}

			ScriptMgr::Yield(25ms);

			for (int i = 0; i < 30; i++)
			{
				if (!player.IsValid() || !car || !*Pointers.IsSessionStarted || !player.GetPed())
					break;

				// check if the teleport worked
				if (player.GetPed().GetPosition().GetDistance(coords) <= 5.0f)
					break;

				if (car.HasControl())
					Pointers.MigrateObject(player.GetHandle(), car.GetNetworkObject(), 3);
				// req control immediately after to cycle
				car.RequestControl(0);
				ScriptMgr::Yield(20ms);
			}

			{
				std::lock_guard lock(s_RemoteVehicleWritesMutex);
				s_RemoteVehicleWrites.erase(car.GetNetworkObjectId());
			}
			if (car)
			{
				car.Delete();
			}
		});
	}

	bool Player::PutInVehicle(Vehicle veh, int seat)
	{
		auto ped = GetPed();
		if (!ped || !veh)
			return false;

		if (IsLocal())
		{
			if (!veh.RequestControl(500))
				return false;

			PED::SET_PED_INTO_VEHICLE(ped.GetHandle(), veh.GetHandle(), seat);
			ScriptMgr::Yield(100ms);
			return PED::IS_PED_IN_VEHICLE(ped.GetHandle(), veh.GetHandle(), false);
		}

		if (!veh.IsNetworked() || !ped.IsNetworked())
			return false;

		const int slot = seat < 0 ? 0 : seat;
		if (slot >= 16)
			return false;

		if (!GetRemoteVehicleWriteHook())
			return false;

		const auto object_id = veh.GetNetworkObjectId();
		{
			std::lock_guard lock(s_RemoteVehicleWritesMutex);
			RemoteVehicleWrite write{};
			write.m_Player = *this;
			write.m_Seat = slot;
			s_RemoteVehicleWrites[object_id] = write;
		}

		// Their client applies the occupant on the next pack of this node. A
		// pack only goes out when the object changes owner or moves, so cycle
		// ownership the way the remote teleport does, and stop as soon as the
		// seat reads back on our clone of their ped.
		bool seated = false;
		for (int i = 0; i < 30 && veh.IsValid() && IsValid() && ped.IsValid(); i++)
		{
			if (PED::IS_PED_IN_VEHICLE(ped.GetHandle(), veh.GetHandle(), false))
			{
				seated = true;
				break;
			}

			if (veh.HasControl())
				Pointers.MigrateObject(GetHandle(), veh.GetNetworkObject(), 3);

			veh.RequestControl(0);
			ScriptMgr::Yield(20ms);
		}

		{
			std::lock_guard lock(s_RemoteVehicleWritesMutex);
			s_RemoteVehicleWrites.erase(object_id);
		}

		return seated;
	}

	void Player::SetFallDistanceOverride(float override)
	{
		PLAYER::SET_PLAYER_FALL_DISTANCE_TO_TRIGGER_RAGDOLL_OVERRIDE(GetId(), override);
	}

	int Player::GetMaxArmour()
	{
		return PLAYER::GET_PLAYER_MAX_ARMOUR(GetId()); // Not checking IsValid to let GetId return 0 in SP
	}

	int Player::GetGroup()
	{
		return PLAYER::GET_PLAYER_GROUP(GetId());
	}

	void Player::SetPed(Ped ped, bool delete_old)
	{
		auto old_ped = Self::GetPed();
		PLAYER::CHANGE_PLAYER_PED(GetId(), ped.GetHandle(), true, true);
		Self::Update();
		if (delete_old)
			old_ped.Delete();
	}

	bool Player::operator==(Player other)
	{
		return m_Handle == other.m_Handle;
	}
}