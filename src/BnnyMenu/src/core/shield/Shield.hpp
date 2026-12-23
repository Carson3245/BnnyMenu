#pragma once

namespace BnnyMenu
{
	// Thin client for the be_shield driver. All calls are no-ops when the
	// driver is not loaded, so the menu still works with BattlEye disabled.
	class Shield
	{
	public:
		static bool Open();
		static void Close();
		static bool Ping();

		// Remove this DLL's VADs (and PEB entry, when present) from the game.
		static bool HideSelf();

		// Strip VM rights from other processes' handles to the game.
		static bool Protect();

		// Unlink the driver from the kernel list and delete its device name.
		static bool Cloak();

		// Hide, protect, cloak. Returns false if the driver was not present.
		static bool Apply();
	};
}
