#pragma once

#include <mutex>
#include <string>

namespace BnnyMenu
{
	// Cached view of the session and the local player.
	//
	// Natives are only touched on the script fiber; the renderer reads this
	// copy. The reference menu does the same thing for its info panels, and for
	// the same reason: giving the render thread a native call is how a menu
	// crashes when a script is mid-transition.
	struct SessionState
	{
		bool Online = false;
		bool InSession = false;
		int Players = 0;
		int Scripts = 0;
		int LocalHealth = 0;
		int LocalArmour = 0;
		std::string HostName;
		std::string LocalName;
		std::string VehicleName;
		std::string VehiclePlate;
		std::string GameVersion;
		std::string OnlineVersion;
	};

	class Session
	{
	public:
		static void RunScript();
		static SessionState Get();
		static bool IsOnline();

	private:
		static Session& GetInstance();
		void RunScriptImpl();
		void Update();

		std::mutex m_Mutex;
		SessionState m_State{};
	};
}
