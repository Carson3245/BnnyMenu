#pragma once
#include "core/frontend/manager/Category.hpp"
#include "core/util/Joaat.hpp"
#include "game/frontend/items/Items.hpp"
#include "game/gta/ScriptLocal.hpp"
#include <cstring>

namespace BnnyMenu::Submenus
{
	inline std::shared_ptr<Category> BuildLocalsMenu()
	{
		auto menu = std::make_shared<Category>("Locals");

		menu->AddItem(std::make_shared<ImGuiItem>([] {
			static char script[64] = "freemode";
			static int index = 0;
			static int offset = 0;
			static long long value = 0;
			static int last = 0;

			ImGui::TextUnformatted("Script local");
			ImGui::InputTextWithHint("###local_script", "freemode", script, sizeof(script));
			ImGui::InputInt("Index", &index);
			ImGui::InputInt("Offset", &offset);
			if (index < 0)
				index = 0;

			auto* thread = Scripts::FindScriptThread(Joaat(script));
			if (thread == nullptr)
			{
				ImGui::TextUnformatted("script thread not running");
				return;
			}

			if (ImGui::Button("Read"))
			{
				const ScriptLocal local(thread, static_cast<std::size_t>(index));
				if (local.At(offset).CanAccess())
				{
					value = *local.At(offset).As<long long*>();
					last = 1;
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("Write"))
			{
				const ScriptLocal local(thread, static_cast<std::size_t>(index));
				if (local.At(offset).CanAccess())
				{
					*local.At(offset).As<long long*>() = value;
					last = 1;
				}
			}

			ImGui::InputScalar("Value", ImGuiDataType_S64, &value);
			if (last == 1)
				ImGui::TextUnformatted("local reachable");
		}));

		return menu;
	}
}
