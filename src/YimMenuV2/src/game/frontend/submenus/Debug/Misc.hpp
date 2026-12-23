#pragma once
#include "core/frontend/manager/Category.hpp"
#include "game/frontend/items/Items.hpp"
#include <windows.h>
#include <shellapi.h>

namespace YimMenu::Submenus
{
	inline std::shared_ptr<Category> BuildMiscMenu()
	{
		auto menu = std::make_shared<Category>("Misc");

		menu->AddItem(std::make_shared<ImGuiItem>([] {
			ImGui::TextUnformatted("BnnyMenu // terminal");
			ImGui::TextUnformatted("Insert toggles the menu. Settings live under %APPDATA%\\YimMenuV2.");
		}));

		menu->AddItem(std::make_shared<Button>("Open menu folder", [] {
			char* appdata = nullptr;
			size_t len = 0;
			_dupenv_s(&appdata, &len, "APPDATA");
			const std::string path = std::string(appdata ? appdata : "") + "\\YimMenuV2";
			free(appdata);
			ShellExecuteA(nullptr, "open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		}));

		return menu;
	}
}
