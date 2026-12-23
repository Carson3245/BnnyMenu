#include "World.hpp"
#include "game/frontend/items/Items.hpp"
#include "World/SpawnPed.hpp"
#include "World/TunablesMenu.hpp"

namespace BnnyMenu::Submenus
{
	World::World() :
		#define ICON_FA_GLOBE "\xef\x82\xac"
	    Submenu::Submenu("World", ICON_FA_GLOBE)
	{
		auto main = std::make_shared<Category>("Main");
		auto iplsGroup = std::make_shared<Category>("IPLs");

		// Player ESP reads the session player list through natives and draws in
		// the render callback, so it needs nothing from the offset table to
		// work - the offsets are there for the box geometry and the health bar.
		auto espGroup = std::make_shared<Group>("ESP", 1);
		espGroup->AddItem(std::make_shared<BoolCommandItem>("playeresp"_J));
		espGroup->AddItem(std::make_shared<ConditionalItem>("playeresp"_J, std::make_shared<BoolCommandItem>("playerespname"_J)));
		espGroup->AddItem(std::make_shared<ConditionalItem>("playeresp"_J, std::make_shared<BoolCommandItem>("playerespdistance"_J)));
		espGroup->AddItem(std::make_shared<ConditionalItem>("playeresp"_J, std::make_shared<FloatCommandItem>("playerespmaxdist"_J)));

		auto killPeds = std::make_shared<Group>("Kill", 1);
		killPeds->AddItem(std::make_shared<CommandItem>("killallpeds"_J));
		killPeds->AddItem(std::make_shared<CommandItem>("killallenemies"_J));
		auto deleteOpts = std::make_shared<Group>("Delete", 2);
		deleteOpts->AddItem(std::make_shared<CommandItem>("delpeds"_J));
		deleteOpts->AddItem(std::make_shared<CommandItem>("delvehs"_J));
		deleteOpts->AddItem(std::make_shared<CommandItem>("delobjs"_J));
		deleteOpts->AddItem(std::make_shared<CommandItem>("delcams"_J));
		auto bringOpts = std::make_shared<Group>("Bring", 1);
		bringOpts->AddItem(std::make_shared<CommandItem>("bringpeds"_J));
		bringOpts->AddItem(std::make_shared<CommandItem>("bringvehs"_J));
		bringOpts->AddItem(std::make_shared<CommandItem>("bringobjs"_J));

		auto weatherOpts = std::make_shared<Group>("Weather", 1);
		weatherOpts->AddItem(std::make_shared<ListCommandItem>("weather"_J));
		weatherOpts->AddItem(std::make_shared<ConditionalItem>("forceweather"_J, std::make_shared<CommandItem>("setweather"_J), true));
		weatherOpts->AddItem(std::make_shared<BoolCommandItem>("forceweather"_J));

		auto timeGroup = std::make_shared<Group>("Time");

		auto hms = std::make_shared<Group>("", 1);
		hms->AddItem(std::make_shared<IntCommandItem>("networktimehour"_J, "Hour"));
		hms->AddItem(std::make_shared<IntCommandItem>("networktimeminute"_J, "Minute"));
		hms->AddItem(std::make_shared<IntCommandItem>("networktimesecond"_J, "Second"));
		timeGroup->AddItem(std::move(hms));

		timeGroup->AddItem(std::make_shared<CommandItem>("setnetworktime"_J, "Set"));
		timeGroup->AddItem(std::make_shared<BoolCommandItem>("freezenetworktime"_J, "Freeze"));

		auto otherOpts = std::make_shared<Group>("Other", 1);
		otherOpts->AddItem(std::make_shared<BoolCommandItem>("pedsignore"_J));
		otherOpts->AddItem(std::make_shared<BoolCommandItem>("PedRiotMode"_J));
		otherOpts->AddItem(std::make_shared<BoolCommandItem>("CopsDispatch"_J));
		otherOpts->AddItem(std::make_shared<BoolCommandItem>("enablecreatordevmode"_J));
		otherOpts->AddItem(std::make_shared<BoolCommandItem>("infiniteboundary"_J));

		auto reality = std::make_shared<Group>("Reality");
		reality->AddItem(std::make_shared<CommandItem>("mirrorworld"_J));
		reality->AddItem(std::make_shared<BoolCommandItem>("mirrorloop"_J));
		reality->AddItem(std::make_shared<CommandItem>("mirrorworldz"_J));
		reality->AddItem(std::make_shared<CommandItem>("mirrorplayers"_J));
		reality->AddItem(std::make_shared<BoolCommandItem>("skycity"_J));
		reality->AddItem(std::make_shared<CommandItem>("blackhole"_J));
		reality->AddItem(std::make_shared<BoolCommandItem>("skymeteors"_J));
		reality->AddItem(std::make_shared<BoolCommandItem>("rainbowworld"_J));

		main->AddItem(std::move(killPeds));
		main->AddItem(std::move(deleteOpts));
		main->AddItem(std::move(bringOpts));
		main->AddItem(std::move(weatherOpts));
		main->AddItem(std::move(otherOpts));
		main->AddItem(timeGroup);
		main->AddItem(reality);

		iplsGroup->AddItem(std::make_shared<ListCommandItem>("iplselector"_J));
		iplsGroup->AddItem(std::make_shared<CommandItem>("loadipl"_J));
		iplsGroup->AddItem(std::make_shared<CommandItem>("unloadipl"_J));
		iplsGroup->AddItem(std::make_shared<CommandItem>("ipltp"_J));

		main->AddItem(espGroup);

		AddCategory(std::move(main));
		AddCategory(std::move(BuildSpawnPedMenu()));
		AddCategory(std::move(iplsGroup));
		AddCategory(BuildTunablesMenu());
	}
};