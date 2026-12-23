#pragma once
#include "core/frontend/manager/Category.hpp"
#include "core/util/Joaat.hpp"
#include "game/frontend/items/Items.hpp"
#include "game/gta/Scripts.hpp"

namespace BnnyMenu::Submenus
{
	inline std::shared_ptr<Category> BuildScriptsMenu()
	{
		auto menu = std::make_shared<Category>("Scripts");

		menu->AddItem(std::make_shared<ImGuiItem>([] {
			static char script[64] = "freemode";

			ImGui::TextUnformatted("Script control");
			ImGui::InputTextWithHint("###scripts_script", "freemode", script, sizeof(script));
			const joaat_t hash = Joaat(script);

			if (Scripts::IsScriptActive(hash))
				ImGui::TextUnformatted("running");
			else
				ImGui::TextUnformatted("not running");

			if (ImGui::Button("Start"))
				Scripts::StartScript(hash);
			ImGui::SameLine();
			if (ImGui::Button("Force host"))
			{
				if (auto* thread = Scripts::FindScriptThread(hash))
					Scripts::ForceScriptHost(thread);
			}
		}));

		return menu;
	}
}
