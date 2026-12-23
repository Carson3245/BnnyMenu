#pragma once

namespace BnnyMenu
{
	// Ctrl+F over every registered command: filter by label or description,
	// click or press Enter to run. Toggles flip; one-shots go through FiberPool
	// so their natives still run on a script thread.
	class CommandPalette
	{
	public:
		static void Toggle();
		static void Open();
		static void Close();
		static bool IsOpen();
		static void Draw();
	};
}
