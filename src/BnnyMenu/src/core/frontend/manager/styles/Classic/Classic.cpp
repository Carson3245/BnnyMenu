#include "game/pointers/Pointers.hpp"
#include "game/frontend/Menu.hpp"
#include "core/frontend/manager/UIManager.hpp"
#include "game/frontend/submenus/Settings/GUISettings.hpp"

namespace BnnyMenu
{
	// BnnyMenu terminal layout: one flat window, a brand band, the submenu
	// rail on the left and the options column on the right. Sharp corners and
	// the phosphor palette come from Themes.cpp.
	void RenderClassicTheme()
	{
		BnnyMenu::SyncColorCommandsToStyle();

		const float windowWidth = (*BnnyMenu::Pointers.ScreenResX / 2.6f) < 720.0f
		                              ? (*BnnyMenu::Pointers.ScreenResX / 2.6f)
		                              : 720.0f;
		const float centerX = (*BnnyMenu::Pointers.ScreenResX - windowWidth) / 2.0f;
		const float centerY = *BnnyMenu::Pointers.ScreenResY / 5.0f;
		const ImVec2 windowSize(windowWidth, *BnnyMenu::Pointers.ScreenResY / 2.2f);

		ImGui::SetNextWindowSize(windowSize, ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(centerX, centerY), ImGuiCond_FirstUseEver);

		ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar |
		                         ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse;
		if (ImGui::Begin("##BnnyMenuWindow", nullptr, flags))
		{
			const float panelWidth = ImGui::GetWindowWidth();
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.227f, 0.910f, 0.431f, 1.0f));
			ImGui::TextUnformatted("BNNYMENU");
			ImGui::PopStyleColor();
			ImGui::SameLine(panelWidth - 150.0f);
			ImGui::TextDisabled("terminal // insert");
			ImGui::Separator();

			if (ImGui::BeginChild("##submenus", ImVec2(132, ImGui::GetContentRegionAvail().y), true,
			                      ImGuiWindowFlags_NoTitleBar))
			{
				const auto& submenus = BnnyMenu::UIManager::GetSubmenus();
				auto activeSubmenu = BnnyMenu::UIManager::GetActiveSubmenu();

				for (auto& submenu : submenus)
				{
					if (ImGui::Selectable(submenu->m_Name.data(), (submenu == activeSubmenu)))
					{
						BnnyMenu::UIManager::SetActiveSubmenu(submenu);
						BnnyMenu::UIManager::SetShowContentWindow(true);
					}
				}
			}
			ImGui::EndChild();

			ImGui::SameLine();

			if (ImGui::BeginChild("##content", ImVec2(0, 0), false,
			                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
			{
				if (ImGui::BeginChild("##minisubmenus", ImVec2(0, 44), true,
				                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
				{
					auto activeSubmenu = BnnyMenu::UIManager::GetActiveSubmenu();
					if (activeSubmenu)
						activeSubmenu->DrawCategorySelectors();
				}
				ImGui::EndChild();

				if (ImGui::BeginChild("##options", ImVec2(0, 0), true))
				{
					auto optionsFont = BnnyMenu::UIManager::GetOptionsFont();
					if (optionsFont)
						ImGui::PushFont(optionsFont);

					auto activeSubmenu = BnnyMenu::UIManager::GetActiveSubmenu();
					if (activeSubmenu)
						activeSubmenu->Draw();

					if (optionsFont)
						ImGui::PopFont();
				}
				ImGui::EndChild();
			}
			ImGui::EndChild();
		}
		ImGui::End();
	}
}
