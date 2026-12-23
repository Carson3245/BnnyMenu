#pragma once
#include "PlayerData.hpp"
#include "game/gta/Player.hpp"

#include <array>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <unordered_map>

namespace BnnyMenu
{
	class Players
	{
		std::unordered_map<uint8_t, Player> m_Players{};
		std::array<PlayerData, 32> m_PlayerDatas{};
		Player m_SelectedPlayer{};
		std::mutex m_Mutex;

	public:
		static void Init()
		{
			GetInstance().InitImpl();
		}

		static void Shutdown()
		{
			GetInstance().ShutdownImpl();
		}

		static void OnPlayerJoin(CNetGamePlayer* player)
		{
			GetInstance().OnPlayerJoinImpl(player);
		}

		static void OnPlayerLeave(CNetGamePlayer* player)
		{
			GetInstance().OnPlayerLeaveImpl(player);
		}

		static Player GetSelected()
		{
			auto& instance = GetInstance();
			std::lock_guard lock(instance.m_Mutex);
			return instance.m_SelectedPlayer;
		}

		static void SetSelected(Player player)
		{
			auto& instance = GetInstance();
			std::lock_guard lock(instance.m_Mutex);
			instance.m_SelectedPlayer = player;
		}

		// Join and leave are hooked on the network thread. Every caller that
		// iterates gets a copy, so a rehash cannot invalidate a live iterator
		// on the render or script thread.
		static std::unordered_map<uint8_t, Player> GetPlayers()
		{
			auto& instance = GetInstance();
			std::lock_guard lock(instance.m_Mutex);
			return instance.m_Players;
		}

		static Player GetByRID(uint64_t rid)
		{
			return GetInstance().GetByRIDImpl(rid);
		}

		static Player GetByHostToken(uint64_t token)
		{
			return GetInstance().GetByHostTokenImpl(token);
		}

		static Player GetByMessageId(int id)
		{
			return GetInstance().GetByMessageIdImpl(id);
		}

		// The slot array never rehashes, so a reference cannot be invalidated
		// by another player joining or leaving.
		static PlayerData& GetPlayerData(uint8_t idx)
		{
			auto& instance = GetInstance();
			return idx < instance.m_PlayerDatas.size() ? instance.m_PlayerDatas[idx]
			                                           : InvalidPlayerData();
		}

		static Player GetRandom()
		{
			auto players = GetPlayers();

			if (players.empty())
			{
				return Player();
			}

			uint8_t random = static_cast<uint8_t>(rand() % players.size());
			auto it = std::next(players.begin(), random);
			return it->second;
		}

	private:
		static PlayerData& InvalidPlayerData();

		static Players& GetInstance()
		{
			static Players Instance;
			return Instance;
		}

		void InitImpl();
		void ShutdownImpl();

		void OnPlayerJoinImpl(CNetGamePlayer* player);
		void OnPlayerLeaveImpl(CNetGamePlayer* player);
		Player GetByRIDImpl(uint64_t rid);
		Player GetByHostTokenImpl(uint64_t token);
		Player GetByMessageIdImpl(int id);
	};
}
