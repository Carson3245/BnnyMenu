#pragma once

namespace rage
{
	class scrThread;
}

namespace BnnyMenu::Features
{
	// Gift-owned copy of the vehicle reward runner. The gift claim, the RP and
	// the weapon gift must not share state with SavePersonalVehicle's own
	// runner: the original feature keeps upstream's code untouched, and a gift
	// that opens AM_MP_VEHICLE_REWARD cannot collide with a user invoking
	// Save Personal Vehicle at the same time.
	class GiftVehicleReward
	{
		static GiftVehicleReward& GetInstance()
		{
			static GiftVehicleReward instance;
			return instance;
		}

		void RunScriptImpl();

		bool m_ShouldRunScript = false;
		bool m_StartedByUs = false;
		rage::scrThread* m_Thread = nullptr;

	public:
		static void RunScript()
		{
			GetInstance().RunScriptImpl();
		}

		static void SetShouldRunScript(bool run)
		{
			GetInstance().m_ShouldRunScript = run;
		}
	};
}
