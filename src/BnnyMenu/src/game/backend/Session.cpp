#include "Session.hpp"

#include "core/backend/ScriptMgr.hpp"
#include "core/scripting/LuaManager.hpp"
#include "game/backend/Players.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"
#include "game/pointers/Pointers.hpp"

namespace BnnyMenu
{
	// The Lua callback is a raw function pointer, so the count lives outside it.
	static int s_LoadedScripts = 0;

	static void CountLoadedScript(std::shared_ptr<LuaScript>& script)
	{
		if (script->IsRunning())
			++s_LoadedScripts;
	}

	Session& Session::GetInstance()
	{
		static Session instance;
		return instance;
	}

	SessionState Session::Get()
	{
		auto& self = GetInstance();
		std::lock_guard lock(self.m_Mutex);
		return self.m_State;
	}

	bool Session::IsOnline()
	{
		return Get().Online;
	}

	void Session::RunScript()
	{
		GetInstance().RunScriptImpl();
	}

	void Session::RunScriptImpl()
	{
		while (g_Running)
		{
			Update();
			ScriptMgr::Yield(250ms);
		}
	}

	void Session::Update()
	{
		SessionState next{};
		next.GameVersion = Pointers.GameVersion ? Pointers.GameVersion : "";
		next.OnlineVersion = Pointers.OnlineVersion ? Pointers.OnlineVersion : "";
		next.InSession = NETWORK::NETWORK_IS_IN_SESSION();
		next.Online = NETWORK::NETWORK_IS_SESSION_STARTED();

		int players = 0;
		for (auto& [id, player] : Players::GetPlayers())
		{
			if (!player.IsValid())
				continue;

			++players;

			if (next.HostName.empty() && player.IsHost())
			{
				if (const char* name = player.GetName())
					next.HostName = name;
			}
		}
		next.Players = players;

		if (auto self = Self::GetPlayer(); self.IsValid())
		{
			if (const char* name = self.GetName())
				next.LocalName = name;
		}

		if (auto ped = Self::GetPed(); ped.IsValid())
		{
			next.LocalHealth = ENTITY::GET_ENTITY_HEALTH(ped.GetHandle());
			next.LocalArmour = PED::GET_PED_ARMOUR(ped.GetHandle());
		}

		if (auto vehicle = Self::GetVehicle(); vehicle.IsValid())
		{
			next.VehicleName = vehicle.GetFullName();
			next.VehiclePlate = vehicle.GetPlateText();
		}

		s_LoadedScripts = 0;
		LuaManager::ForAllLoadedScripts(CountLoadedScript);
		next.Scripts = s_LoadedScripts;

		std::lock_guard lock(m_Mutex);
		m_State = std::move(next);
	}
}
