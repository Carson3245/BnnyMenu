#include "GiftVehicleReward.hpp"

#include "core/backend/ScriptMgr.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Scripts.hpp"
#include "game/gta/ScriptFunction.hpp"
#include "game/gta/ScriptLocal.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/script/locals/VehicleRewardData.hpp"
#include "types/script/globals/FreemodeGeneral.hpp"

namespace BnnyMenu::Features
{
	// The game's own writer is AM_MP_VEHICLE_REWARD's GiveVehicleReward: it
	// writes the MPSV entry and the garage slot on the client that runs it.
	// This runner is the gift path's private copy of the thread handling,
	// separate from SavePersonalVehicle so upstream's feature stays unchanged.
	void GiftVehicleReward::RunScriptImpl()
	{
		while (g_Running)
		{
			ScriptMgr::Yield();

			if (!m_ShouldRunScript)
				continue;

			if (!*Pointers.IsSessionStarted || !Self::GetVehicle().IsValid()) // transition or player left the car: clean up
			{
				if (m_StartedByUs && m_Thread)
				{
					m_Thread->m_Context.m_State = rage::scrThread::State::KILLED;
					m_StartedByUs = false;
				}
				m_Thread = nullptr;
				m_ShouldRunScript = false;
				continue;
			}

			if (!m_Thread)
			{
				if (Scripts::IsScriptActive("AM_MP_VEHICLE_REWARD"_J)) // already running in freemode
				{
					m_Thread = Scripts::FindScriptThread("AM_MP_VEHICLE_REWARD"_J);
				}
				else // start and pause it (e.g. inside a mission)
				{
					int id = Scripts::StartScript("AM_MP_VEHICLE_REWARD"_J, eStackSizes::FRIEND);
					m_Thread = Scripts::FindScriptThreadByID(id);
					if (m_Thread)
					{
						m_Thread->m_Context.m_State = rage::scrThread::State::PAUSED;
						m_StartedByUs = true; // only kill what this runner started
					}
				}
			}

			if (!m_Thread)
			{
				m_ShouldRunScript = false;
				continue;
			}

			if (auto VehicleRewardData = VEHICLE_REWARD_DATA::Get(m_Thread))
			{
				auto VehicleMenuData = ScriptLocal(m_Thread, 195).As<int*>();
				static ScriptFunction giveVehicleReward("AM_MP_VEHICLE_REWARD"_J, ScriptPointer("GiveVehicleReward", "2D 0C 1E 00 00"));
				if (giveVehicleReward.Call<bool>(Self::GetVehicle().GetHandle(), VehicleMenuData, &VehicleRewardData->TransactionStatus, &VehicleRewardData->Garage, &VehicleRewardData->GarageOffset, &VehicleRewardData->ControlStatus, false, true, true, false, 0, -1))
				{
					if (VehicleRewardData->ControlStatus != 3) // slot picked or reward closed
					{
						VehicleRewardData->TransactionStatus = 0;
						VehicleRewardData->Garage = 0;
						VehicleRewardData->GarageOffset = 0;
						VehicleRewardData->ControlStatus = 0;
						if (m_StartedByUs)
						{
							m_Thread->m_Context.m_State = rage::scrThread::State::KILLED;
							m_StartedByUs = false;
						}
						m_Thread = nullptr;
						m_ShouldRunScript = false;
					}
				}
			}
		}
	}
}
