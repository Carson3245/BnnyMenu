#pragma once
#include "core/frontend/manager/Category.hpp"
#include "game/frontend/items/Items.hpp"
#include "game/gta/ScriptGlobal.hpp"

namespace BnnyMenu::Submenus
{
	inline std::shared_ptr<Category> BuildGlobalsMenu()
	{
		auto menu = std::make_shared<Category>("Globals");

		menu->AddItem(std::make_shared<ImGuiItem>([] {
			static int index = 0;
			static long long value = 0;
			static int last = 0; // 0 unknown, 1 readable, -1 unavailable

			ImGui::TextUnformatted("Script global");
			ImGui::InputInt("Index", &index);
			if (index < 0)
				index = 0;

			if (ImGui::Button("Read"))
			{
				const ScriptGlobal global(static_cast<std::size_t>(index));
				if (global.CanAccess())
				{
					value = *global.As<long long*>();
					last = 1;
				}
				else
				{
					last = -1;
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("Write"))
			{
				const ScriptGlobal global(static_cast<std::size_t>(index));
				if (global.CanAccess())
				{
					*global.As<long long*>() = value;
					last = 1;
				}
				else
				{
					last = -1;
				}
			}

			ImGui::InputScalar("Value", ImGuiDataType_S64, &value);
			if (last == 1)
				ImGui::TextUnformatted("global reachable");
			else if (last == -1)
				ImGui::TextUnformatted("global table not loaded");
		}));

		return menu;
	}
}
