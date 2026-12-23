#include "CommandPalette.hpp"

#include "core/backend/FiberPool.hpp"
#include "core/commands/Command.hpp"
#include "core/commands/Commands.hpp"
#include "game/frontend/GUI.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace BnnyMenu
{
	namespace
	{
		struct Entry
		{
			joaat_t Hash;
			std::string Label;
			std::string LowerLabel;
			std::string Description;
			std::string LowerDescription;
			bool Toggle;
			bool State;
		};

		bool s_Open = false;
		bool s_Focus = false;
		bool s_NeedsBuild = false;
		char s_Query[128]{};
		std::vector<Entry> s_Entries;
		double s_BuiltAt = 0.0;

		std::string Lower(std::string_view text)
		{
			std::string lower(text);
			std::transform(lower.begin(), lower.end(), lower.begin(),
			               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return lower;
		}

		void Rebuild()
		{
			s_Entries.clear();
			for (auto& [hash, command] : Commands::GetCommands())
			{
				if (!command || command->GetLabel().empty())
					continue;

				Entry entry{};
				entry.Hash = hash;
				entry.Label = command->GetLabel();
				entry.LowerLabel = Lower(entry.Label);
				entry.Description = command->GetDescription();
				entry.LowerDescription = Lower(entry.Description);
				entry.Toggle = command->IsToggle();
				entry.State = entry.Toggle && command->GetToggleState();
				s_Entries.push_back(std::move(entry));
			}

			std::sort(s_Entries.begin(), s_Entries.end(),
			          [](const Entry& a, const Entry& b) { return a.LowerLabel < b.LowerLabel; });

			s_BuiltAt = ImGui::GetTime();
			s_NeedsBuild = false;
		}

		void Run(joaat_t hash)
		{
			Command* command = Commands::GetCommand(hash);
			if (!command)
				return;

			if (command->IsToggle())
			{
				command->SetToggleState(!command->GetToggleState());
			}
			else
			{
				FiberPool::Push([command] {
					command->Call();
				});
			}

			CommandPalette::Close();
		}
	}

	void CommandPalette::Open()
	{
		if (!s_Open)
		{
			s_Open = true;
			s_Focus = true;
			s_NeedsBuild = true;
			s_Query[0] = 0;
		}
	}

	void CommandPalette::Close()
	{
		s_Open = false;
		s_Query[0] = 0;
	}

	void CommandPalette::Toggle()
	{
		if (s_Open)
			Close();
		else
			Open();
	}

	bool CommandPalette::IsOpen()
	{
		return s_Open;
	}

	void CommandPalette::Draw()
	{
		if (!s_Open || !GUI::IsOpen())
			return;

		// Lua can add and remove commands at runtime; the list is rebuilt on
		// open and refreshed if it has been sitting for a while. Rebuild runs
		// inside the frame: the window procedure has no ImGui context.
		if (s_NeedsBuild || ImGui::GetTime() - s_BuiltAt > 5.0)
			Rebuild();

		ImGui::SetNextWindowSize(ImVec2(560.0f, 440.0f), ImGuiCond_Appearing);
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
		                        ImVec2(0.5f, 0.5f));

		if (!ImGui::Begin("Command Palette##commandpalette", &s_Open,
		                  ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings))
		{
			ImGui::End();
			return;
		}

		if (s_Focus)
		{
			ImGui::SetKeyboardFocusHere();
			s_Focus = false;
		}

		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##query", "Search commands...", s_Query, sizeof(s_Query));

		const std::string query = Lower(s_Query);

		ImGui::Separator();

		joaat_t firstMatch = 0;
		bool hasFirst = false;
		int shown = 0;

		ImGui::BeginChild("##results", ImVec2(0.0f, -ImGui::GetTextLineHeightWithSpacing() * 2.0f), false);
		for (const Entry& entry : s_Entries)
		{
			if (!query.empty() && entry.LowerLabel.find(query) == std::string::npos &&
			    entry.LowerDescription.find(query) == std::string::npos)
				continue;

			if (!hasFirst)
			{
				firstMatch = entry.Hash;
				hasFirst = true;
			}

			ImGui::PushID(static_cast<int>(entry.Hash));

			const std::string label = entry.Toggle ? entry.Label + (entry.State ? "  [on]" : "  [off]") : entry.Label;
			if (ImGui::Selectable(label.c_str()))
				Run(entry.Hash);

			if (ImGui::IsItemHovered() && !entry.LowerDescription.empty())
			{
				ImGui::BeginTooltip();
				ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
				ImGui::TextUnformatted(entry.Description.c_str());
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}

			ImGui::PopID();
			++shown;
		}

		if (shown == 0)
			ImGui::TextDisabled("No command matches.");

		ImGui::EndChild();

		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
			Close();
		else if (hasFirst && ImGui::IsKeyPressed(ImGuiKey_Enter))
			Run(firstMatch);

		ImGui::TextDisabled("%d match%s | Enter runs the first | Esc closes", shown, shown == 1 ? "" : "es");

		ImGui::End();
	}
}
