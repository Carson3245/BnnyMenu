#include "Gift.hpp"

#include "core/backend/FiberPool.hpp"
#include "core/commands/Commands.hpp"
#include "core/commands/StringCommand.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/data/Vehicles.hpp"
#include "game/gta/data/Weapons.hpp"

#include <algorithm>
#include <atomic>
#include <string>
#include <unordered_map>
#include <vector>

namespace BnnyMenu::Submenus
{
	std::shared_ptr<Category> BuildGiftMenu()
	{
		auto menu = std::make_shared<Category>("Gift");

		auto cash = std::make_shared<Group>("Cash");
		cash->AddItem(std::make_shared<IntCommandItem>("giftcashamount"_J));
		cash->AddItem(std::make_shared<PlayerCommandItem>("givecash"_J, "Give Cash"));
		cash->AddItem(std::make_shared<CommandItem>("givecashall"_J, "Give Cash to All"));
		cash->AddItem(std::make_shared<BoolCommandItem>("cashdrop"_J, "Cash Drop"));
		menu->AddItem(cash);

		auto rp = std::make_shared<Group>("RP");
		rp->AddItem(std::make_shared<IntCommandItem>("giftrpamount"_J));
		rp->AddItem(std::make_shared<PlayerCommandItem>("giverp"_J, "Give RP"));
		rp->AddItem(std::make_shared<CommandItem>("giverpall"_J, "Give RP to All"));
		menu->AddItem(rp);

		auto vehicle = std::make_shared<Group>("Vehicle");

		// Same searchable list as the spawn menu: type a name, pick a car.
		vehicle->AddItem(std::make_shared<ImGuiItem>([] {
			static std::vector<std::string> displayNames{};
			static std::vector<std::string> modelNames{};
			static std::atomic<bool> loaded{false};

			static bool init = [] {
				FiberPool::Push([] {
					std::vector<std::string> display;
					std::vector<std::string> models;
					std::unordered_map<std::string, int> nameCount;

					for (auto& veh : g_VehicleHashes)
					{
						std::string gxt = VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(veh);
						std::string displayName = HUD::GET_FILENAME_FOR_AUDIO_CONVERSATION(gxt.c_str());
						if (gxt == "NULL")
							continue;

						std::string finalName = displayName == "NULL" ? gxt : displayName;

						int& count = nameCount[finalName];
						if (count > 0)
							finalName += " " + std::to_string(count + 1);
						++count;

						display.push_back(finalName);
						models.push_back(gxt);
					}

					displayNames = std::move(display);
					modelNames   = std::move(models);
					loaded.store(true, std::memory_order_release);
				});
				return true;
			}();

			static char search[64];
			ImGui::SetNextItemWidth(300.f);
			ImGui::InputTextWithHint("Name", "Search", search, sizeof(search));

			if (!loaded.load(std::memory_order_acquire))
			{
				ImGui::Text("Natives not cached yet.");
			}
			else
			{
				const int visible  = std::min(20, static_cast<int>(displayNames.size()));
				const float height = visible * ImGui::GetTextLineHeightWithSpacing();
				if (ImGui::BeginListBox("##giftvehicles", {300.f, height}))
				{
					std::string lower = search;
					std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

					for (int i = 0; i < displayNames.size(); i++)
					{
						auto lowerName = displayNames[i];
						std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);

						if (lowerName.find(lower) == std::string::npos)
							continue;

						ImGui::PushID(i);
						if (ImGui::Selectable(displayNames[i].c_str()))
						{
							if (auto cmd = Commands::GetCommand<StringCommand>("givevehmodel"_J))
								cmd->SetStringValue(modelNames[i]);
						}
						ImGui::PopID();
					}

					ImGui::EndListBox();
				}
			}

			if (auto cmd = Commands::GetCommand<StringCommand>("givevehmodel"_J))
				ImGui::Text("Selected: %s", cmd->GetString().c_str());
		}));

		vehicle->AddItem(std::make_shared<BoolCommandItem>("givevehmaxed"_J));
		vehicle->AddItem(std::make_shared<BoolCommandItem>("givevehseat"_J));
		vehicle->AddItem(std::make_shared<BoolCommandItem>("givevehstock"_J));
		vehicle->AddItem(std::make_shared<BoolCommandItem>("giftvehtag"_J));
		vehicle->AddItem(std::make_shared<StringCommandItem>("giftvehplate"_J));
		vehicle->AddItem(std::make_shared<PlayerCommandItem>("givevehicle"_J));
		vehicle->AddItem(std::make_shared<PlayerCommandItem>("giftowned"_J));
		vehicle->AddItem(std::make_shared<PlayerCommandItem>("giftstreet"_J, "Gift Street Car"));
		vehicle->AddItem(std::make_shared<CommandItem>("meetstage"_J, "Stage At Meet"));

		menu->AddItem(vehicle);

		auto weapons = std::make_shared<Group>("Weapons");
		weapons->AddItem(std::make_shared<ImGuiItem>([] {
			static std::vector<std::string> displayNames{};
			static std::vector<std::string> hashNames{};
			static std::atomic<bool> loaded{false};

			static bool init = [] {
				FiberPool::Push([] {
					std::vector<std::string> display;
					std::vector<std::string> hashes;
					display.reserve(g_WeaponNames.size());
					hashes.reserve(g_WeaponNames.size());

					for (auto name : g_WeaponNames)
					{
						std::string full{name};
						std::string shown = full.rfind("WEAPON_", 0) == 0 ? full.substr(7) : full;
						std::replace(shown.begin(), shown.end(), '_', ' ');
						display.push_back(std::move(shown));
						hashes.push_back(std::move(full));
					}

					displayNames = std::move(display);
					hashNames    = std::move(hashes);
					loaded.store(true, std::memory_order_release);
				});
				return true;
			}();

			static char search[64];
			ImGui::SetNextItemWidth(300.f);
			ImGui::InputTextWithHint("Name##giftweapon", "Search", search, sizeof(search));

			if (!loaded.load(std::memory_order_acquire))
			{
				ImGui::Text("Weapons not cached yet.");
			}
			else
			{
				const int visible  = std::min(20, static_cast<int>(displayNames.size()));
				const float height = visible * ImGui::GetTextLineHeightWithSpacing();
				if (ImGui::BeginListBox("##giftweapons", {300.f, height}))
				{
					std::string lower = search;
					std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

					for (int i = 0; i < displayNames.size(); i++)
					{
						auto lowerName = displayNames[i];
						std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);

						if (lowerName.find(lower) == std::string::npos)
							continue;

						ImGui::PushID(i);
						if (ImGui::Selectable(displayNames[i].c_str()))
						{
							if (auto cmd = Commands::GetCommand<StringCommand>("giftweaponname"_J))
								cmd->SetStringValue(hashNames[i]);
						}
						ImGui::PopID();
					}

					ImGui::EndListBox();
				}
			}

			if (auto cmd = Commands::GetCommand<StringCommand>("giftweaponname"_J))
				ImGui::Text("Selected: %s", cmd->GetString().c_str());
		}));
		weapons->AddItem(std::make_shared<IntCommandItem>("giftweaponammo"_J));
		weapons->AddItem(std::make_shared<PlayerCommandItem>("giveweapon"_J, "Give Weapon"));
		weapons->AddItem(std::make_shared<CommandItem>("giveweaponall"_J, "Give Weapon to All"));
		menu->AddItem(weapons);

		// The receiving side. These run on the client that got the car: the
		// toggle accepts a claim event from another player running this menu,
		// one reads the gift tags back, the other starts the game's own save.
		auto recipient = std::make_shared<Group>("Recipient");
		recipient->AddItem(std::make_shared<BoolCommandItem>("acceptgifts"_J));
		recipient->AddItem(std::make_shared<CommandItem>("giftcheck"_J));
		recipient->AddItem(std::make_shared<CommandItem>("claimgifted"_J));
		recipient->AddItem(std::make_shared<CommandItem>("tagpv"_J, "Tag Car As My PV"));

		menu->AddItem(recipient);

		return menu;
	}
}
