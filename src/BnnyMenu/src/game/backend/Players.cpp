#include "Players.hpp"
#include "core/scripting/LuaManager.hpp"
#include "game/backend/SavedPlayers.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/CNetGamePlayer.hpp"
#include "types/network/CNetworkPlayerMgr.hpp"
#include "types/network/rlGamerInfo.hpp"

namespace
{
	BnnyMenu::PlayerData g_InvalidPlayerData{};
}

namespace BnnyMenu
{
	PlayerData& Players::InvalidPlayerData()
	{
		return g_InvalidPlayerData;
	}

	void Players::InitImpl()
	{
		for (uint8_t idx = 0; idx < 32u; idx++)
		{
			if (const auto netPlayer = Pointers.GetNetPlayerFromPid(idx);
			    netPlayer && netPlayer->IsPhysical() && netPlayer == (*Pointers.NetworkPlayerMgr)->m_Players[idx])
			{
				OnPlayerJoin(netPlayer);
			}
		}

		LuaManager::DispatchEvent(MenuEvent::PlayerMgrInit, [](lua_State*){
			return 0;
		});
	}

	void Players::ShutdownImpl()
	{
		{
			std::lock_guard lock(m_Mutex);
			m_SelectedPlayer = nullptr;
			m_Players.clear();
			m_PlayerDatas.fill(PlayerData{});
		}

		LuaManager::DispatchEvent(MenuEvent::PlayerMgrShutdown, [](lua_State*){
			return 0;
		});
	}

	void Players::OnPlayerJoinImpl(CNetGamePlayer* player)
	{
		if (!player || player->m_PlayerIndex >= m_PlayerDatas.size())
			return;

		auto new_player = Player(player);

		{
			std::lock_guard lock(m_Mutex);
			m_Players[player->m_PlayerIndex] = new_player;
			m_PlayerDatas[player->m_PlayerIndex] = PlayerData{};
		}

		SavedPlayers::OnPlayerJoin(new_player);

		LuaManager::DispatchEvent(MenuEvent::PlayerJoin, [player](lua_State* state){
			lua_pushinteger(state, player->m_PlayerIndex);
			lua_pushstring(state, player->GetName());
			return 2;
		});
	}

	void Players::OnPlayerLeaveImpl(CNetGamePlayer* player)
	{
		if (!player)
			return;

		{
			std::lock_guard lock(m_Mutex);
			if (m_SelectedPlayer == player)
				m_SelectedPlayer = nullptr;
			m_Players.erase(player->m_PlayerIndex);
			if (player->m_PlayerIndex < m_PlayerDatas.size())
				m_PlayerDatas[player->m_PlayerIndex] = PlayerData{};
		}

		LuaManager::DispatchEvent(MenuEvent::PlayerLeave, [player](lua_State* state){
			lua_pushstring(state, player->GetName());
			return 1;
		});
	}

	Player Players::GetByRIDImpl(uint64_t rid)
	{
		auto players = GetPlayers();

		for (auto& [idx, player] : players)
		{
			if (auto info = player.GetGamerInfo(); info && info->m_GamerHandle.m_RockstarId == rid)
			{
				return player;
			}
		}

		return nullptr;
	}

	Player Players::GetByHostTokenImpl(uint64_t token)
	{
		auto players = GetPlayers();

		for (auto& [idx, player] : players)
		{
			if (auto info = player.GetGamerInfo(); info && info->m_HostToken == token)
			{
				return player;
			}
		}

		return nullptr;
	}

	Player Players::GetByMessageIdImpl(int id)
	{
		auto players = GetPlayers();

		for (auto& [idx, player] : players)
		{
			if (player.IsValid() && player.GetHandle()->m_MessageId == id)
			{
				return player;
			}
		}

		return nullptr;
	}
}
