#include "core/commands/ListCommand.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Scripts.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/script/globals/GPBD_FM_3.hpp"

#include <vector>
#include <iterator>

namespace BnnyMenu::Features
{
	static std::vector<std::pair<int, const char*>> g_ForceActivityTypes = {
	    {0, "Hold Up"},
	    {1, "Crate Drop"},
	    {2, "Import/Export"},
	    {3, "Hunt the Beast"},
	    {4, "King of the Castle"},
	    {5, "Penned In"},
	    {6, "Dead Drop"},
	    {7, "Hot Property"},
	    {8, "Terminate"},
	    {9, "Yacht Robbery"},
	    {10, "Headhunter"},
	    {11, "Sightseer"},
	    {12, "Business Battles"},
	    {13, "Casino Heist"},
	    {14, "Island Heist"},
	    {15, "Vehicle Robbery"},
	    {16, "Payphone Hit"},
	    {17, "Dispatch Work"},
	    {18, "Bounty Targets"},
	    {19, "Pizza Delivery"},
	    {20, "Survival"},
	    {21, "Kortz Center Task"},
	};

	static const joaat_t g_ForceActivityHashes[] = {
	    "AM_HOLD_UP"_J,
	    "AM_CRATE_DROP"_J,
	    "AM_ImportExport"_J,
	    "AM_HUNT_THE_BEAST"_J,
	    "AM_KING_OF_THE_CASTLE"_J,
	    "AM_PENNED_IN"_J,
	    "AM_DEAD_DROP"_J,
	    "AM_HOT_PROPERTY"_J,
	    "GB_TERMINATE"_J,
	    "GB_YACHT_ROB"_J,
	    "GB_HEADHUNTER"_J,
	    "GB_SIGHTSEER"_J,
	    "BUSINESS_BATTLES"_J,
	    "GB_CASINO_HEIST"_J,
	    "fm_content_island_heist"_J,
	    "fm_content_vehrob_task"_J,
	    "fm_content_payphone_hit"_J,
	    "fm_content_dispatch_work"_J,
	    "fm_content_bounty_targets"_J,
	    "fm_content_pizza_delivery"_J,
	    "fm_content_survival"_J,
	    "fm_content_kortz_task"_J,
	};

	static ListCommand _ForceActivityType{"forceactivitytype", "Activity", "Freemode activity to force on the target", g_ForceActivityTypes, 0};

	class ForceActivity : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		static void Force(int bits)
		{
			if (!bits || !*Pointers.IsSessionStarted)
				return;

			if (!Scripts::SafeToModifyFreemodeBroadcastGlobals())
				return;

			if (!GPBD_FM_3::Get())
				return;

			const int index = _ForceActivityType.GetState();
			if (index < 0 || index >= static_cast<int>(std::size(g_ForceActivityHashes)))
				return;

			Scripts::ForceScriptOnPlayer(g_ForceActivityHashes[index], bits);
		}

		virtual void OnCall(Player player) override
		{
			if (!player.IsValid() || player.GetId() >= 32)
				return;

			Force(1 << player.GetId());
		}

		virtual void OnCall(const std::vector<Player>& players) override
		{
			int bits = 0;
			for (auto& player : players)
				if (player.IsValid() && player.GetId() < 32)
					bits |= 1 << player.GetId();

			Force(bits);
		}
	};

	static ForceActivity _ForceActivity{"forceactivity", "Force Activity", "Sends a force-mission event to the selected player, loading them into the chosen freemode activity."};
}
