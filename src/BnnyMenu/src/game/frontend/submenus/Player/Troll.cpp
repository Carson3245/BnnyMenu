#include "Troll.hpp"

namespace BnnyMenu::Submenus
{
	std::shared_ptr<Category> BuildTrollMenu()
	{
		auto menu = std::make_shared<Category>("Troll");

		auto general = std::make_shared<Group>("General");
		auto abuse = std::make_shared<Group>("Abuse");
		auto bounty = std::make_shared<Group>("Bounty", 1);
		auto vehicle = std::make_shared<Group>("Vehicle");

		general->AddItem(std::make_shared<PlayerCommandItem>("sendsext"_J));
		general->AddItem(std::make_shared<PlayerCommandItem>("sendphantomcar"_J));
		general->AddItem(std::make_shared<PlayerCommandItem>("sendgooch"_J));
		general->AddItem(std::make_shared<PlayerCommandItem>("giveweapons"_J));

		abuse->AddItem(std::make_shared<PlayerCommandItem>("launchplayer"_J));
		abuse->AddItem(std::make_shared<PlayerCommandItem>("sendtoair"_J));
		abuse->AddItem(std::make_shared<PlayerCommandItem>("yeetplayer"_J));
		abuse->AddItem(std::make_shared<PlayerCommandItem>("carblast"_J));
		abuse->AddItem(std::make_shared<PlayerCommandItem>("ragdollplayer"_J));
		abuse->AddItem(std::make_shared<PlayerCommandItem>("igniteplayer"_J));
		abuse->AddItem(std::make_shared<PlayerCommandItem>("danceplayer"_J));

		bounty->AddItem(std::make_shared<IntCommandItem>("bountyamount"_J, "Amount"));
		bounty->AddItem(std::make_shared<BoolCommandItem>("anonymousbounty"_J, "Anonymous"));
		bounty->AddItem(std::make_shared<PlayerCommandItem>("setbounty"_J));

		vehicle->AddItem(std::make_shared<PlayerCommandItem>("deleteveh"_J));

		menu->AddItem(general);
		menu->AddItem(abuse);
		menu->AddItem(bounty);
		menu->AddItem(vehicle);

		return menu;
	}
}
