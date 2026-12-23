#include "Overlay.hpp"
#include "Menu.hpp"
#include "core/commands/BoolCommand.hpp"
#include "game/backend/Session.hpp"
#include "game/pointers/Pointers.hpp"
#include "game/gta/invoker/Invoker.hpp"

namespace BnnyMenu::Features
{
	BoolCommand _OverlayEnabled("overlay", "Overlay Enabled", "Show an info overlay at the top left corner of the screen");
	BoolCommand _OverlayShowFPS("overlayfps", "Overlay Show FPS", "Show frame rate in the info overlay");
	BoolCommand _OverlaySession("overlaysession", "Overlay Session", "Show session state, player count and host");
	BoolCommand _OverlayLocal("overlaylocal", "Overlay Local Player", "Show your name, health, armour and vehicle");
	BoolCommand _OverlayBuild("overlaybuild", "Overlay Build", "Show game version, online version and loaded script count");
}

namespace BnnyMenu
{
	void Overlay::Draw()
	{
		if (!Features::_OverlayEnabled.GetState() || !NativeInvoker::AreHandlersCached())
			return;

		ImGui::SetNextWindowSize(ImVec2(*Pointers.ScreenResX - 10.0f, *Pointers.ScreenResY - 10.0f), ImGuiCond_Always);
		ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
		ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		ImGui::PushFont(Menu::Font::g_OverlayFont);

		ImGui::Begin("##overlay", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs);

		if (Features::_OverlayShowFPS.GetState())
			ImGui::Text("FPS: %d", (int)(ImGui::GetIO().Framerate));

		const auto session = Session::Get();

		if (Features::_OverlaySession.GetState())
		{
			ImGui::Text("Session: %s | Players: %d | Host: %s",
			            session.Online ? "Online" : "Story",
			            session.Players,
			            session.HostName.empty() ? "-" : session.HostName.c_str());
		}

		if (Features::_OverlayLocal.GetState())
		{
			ImGui::Text("%s | HP: %d | AP: %d",
			            session.LocalName.empty() ? "Local player" : session.LocalName.c_str(),
			            session.LocalHealth,
			            session.LocalArmour);

			if (!session.VehicleName.empty())
				ImGui::Text("Vehicle: %s [%s]", session.VehicleName.c_str(), session.VehiclePlate.c_str());
		}

		if (Features::_OverlayBuild.GetState())
		{
			ImGui::Text("Game: %s | Online: %s | Scripts: %d",
			            session.GameVersion.empty() ? "-" : session.GameVersion.c_str(),
			            session.OnlineVersion.empty() ? "-" : session.OnlineVersion.c_str(),
			            session.Scripts);
		}

		ImGui::PopFont();
		ImGui::PopStyleColor();
		ImGui::End();
	}
}
