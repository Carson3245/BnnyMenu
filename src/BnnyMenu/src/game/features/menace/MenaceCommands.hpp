#pragma once
#include <functional>
#include "core/util/Joaat.hpp"

// Menace menu port: runtime hooks for one-shot actions and the static
// registration entry point. Call RegisterMenaceCommands() once after all
// BnnyMenu commands are constructed (Menu::Init does this).
namespace BnnyMenu::Features::Menace
{
	class MenaceRuntime
	{
	public:
		// Register a handler for a Menace one-shot action (Command with kind Action).
		// Handler fires from the command's OnCall on the game thread.
		static void OnAction(joaat_t hash, std::function<void()> handler);
		static void Dispatch(joaat_t hash);
	};

	// Creates the Menace commands that are not backed by an existing BnnyMenu
	// command. Returns the number of commands created.
	int RegisterMenaceCommands();

	// Number of Menace entries (settings.json keys).
	int MenaceEntryCount();
}
