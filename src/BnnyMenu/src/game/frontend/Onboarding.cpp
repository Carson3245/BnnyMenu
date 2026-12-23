#include "Onboarding.hpp"
#include "GUI.hpp"
#include "core/commands/Commands.hpp"
#include "core/commands/BoolCommand.hpp"
#include "game/backend/AnticheatBypass.hpp"
#include "game/pointers/Pointers.hpp"
#include <shellapi.h>

namespace BnnyMenu
{
	static BoolCommand _OnboardingComplete{"$onboardingcomplete", "", ""};

	void ProcessOnboarding()
	{
		if (_OnboardingComplete.GetState())
			return;

		static bool ensure_popup_open = [] {
			ImGui::OpenPopup("IMPORTANT! PLEASE READ!");
			GUI::SetOnboarding(true);
			return true;
		}();

		const auto window_size = ImVec2{700, 500};
		const auto window_position = ImVec2{(*Pointers.ScreenResX - window_size.x) / 2, (*Pointers.ScreenResY - window_size.y) / 2};

		ImGui::SetNextWindowSize(window_size, ImGuiCond_Once);
		ImGui::SetNextWindowPos(window_position, ImGuiCond_Once);

		if (ImGui::BeginPopupModal("IMPORTANT! PLEASE READ!", nullptr, ImGuiWindowFlags_NoSavedSettings))
		{
			ImGui::TextWrapped("%s",
			    "Welcome to BnnyMenu! INSERT or Ctrl+\\ opens the menu. With BattlEye, the ability to join and stay in public sessions is limited. "
			    "You can play only with other BnnyMenu users, or connect to regular BattlEye-protected sessions. "
			    "Regular sessions kick you in under three minutes and may blacklist you for up to two days, even after re-enabling BattlEye.");
			static int value = 0;
			ImGui::RadioButton("Play with BnnyMenu users", &value, 0);
			ImGui::SameLine();
			ImGui::RadioButton("Play with everyone (Broken!)", &value, 1);
			ImGui::TextWrapped("%s",
			    "You can always change your choice by toggling Network > Spoofing > Join BnnyMenu-only Sessions. Our official repository is at "
			    "https://github.com/Carson3245/BnnyMenu. Make sure to only download BnnyMenu from GitHub to avoid malware. "
			    "Use the repository to report bugs, suggest features, and contribute.");
			if (ImGui::Button("Open GitHub"))
			{
				ShellExecuteA(NULL, "open", "https://github.com/Carson3245/BnnyMenu", NULL, NULL, SW_SHOWNORMAL);
			}
			ImGui::SameLine();
			ImGui::TextWrapped("%s",
			    "BnnyMenu is built and maintained by its authors. Check for updates regularly; most of all, have fun.");
			if (ImGui::Button("Close"))
			{
				Commands::GetCommand<BoolCommand>("cheaterpool"_J)->SetState(!value);
				_OnboardingComplete.SetState(true);
				GUI::SetOnboarding(false);
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}
}