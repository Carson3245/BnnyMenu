#include "TunablesMenu.hpp"
#include "game/frontend/items/Items.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/gta/Tunables.hpp"
#include "game/pointers/Pointers.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace YimMenu::Submenus
{
	namespace
	{
		struct Row
		{
			std::string Name;
			std::uint32_t Hash;
			std::uint32_t Index;
		};

		std::vector<Row> s_rows;
		bool s_loaded = false;
		bool s_failed = false;
		char s_filter[96]{};
		int s_selected = -1;
		int s_type = 0; // 0 float, 1 int, 2 bool
		float s_float = 0.0f;
		int s_int = 0;
		bool s_bool = false;
		bool s_readOk = false;

		// tunables-named.csv is generated from tunables.bin plus the decompiled
		// registry: hash,name,index. 6,320 rows on this build; the rest of the
		// 36,796 records are unnamed and stay reachable by hash only.
		void LoadNames()
		{
			if (s_loaded || s_failed)
				return;

			char appdata[MAX_PATH]{};
			if (!GetEnvironmentVariableA("APPDATA", appdata, MAX_PATH))
			{
				s_failed = true;
				return;
			}

			const std::string path = std::string(appdata) + "\\YimMenuV2\\tunables-named.csv";
			std::ifstream file(path);
			if (!file)
			{
				s_failed = true;
				return;
			}

			std::string line;
			std::getline(file, line); // header
			while (std::getline(file, line))
			{
				const auto first = line.find(',');
				const auto second = line.find(',', first == std::string::npos ? 0 : first + 1);
				if (first == std::string::npos || second == std::string::npos)
					continue;

				Row row;
				row.Hash = static_cast<std::uint32_t>(std::strtoul(line.substr(0, first).c_str(), nullptr, 16));
				row.Name = line.substr(first + 1, second - first - 1);
				row.Index = static_cast<std::uint32_t>(std::strtoul(line.substr(second + 1).c_str(), nullptr, 16));
				s_rows.push_back(std::move(row));
			}

			std::sort(s_rows.begin(), s_rows.end(),
			          [](const Row& a, const Row& b) { return a.Name < b.Name; });
			s_loaded = true;
		}

		void ReadSelected()
		{
			s_readOk = false;
			if (s_selected < 0 || s_selected >= static_cast<int>(s_rows.size()))
				return;

			const auto index = s_rows[s_selected].Index;
			if (s_type == 0)
			{
				if (auto at = Tunables::Get<float>(index))
				{
					s_float = *at;
					s_readOk = true;
				}
			}
			else if (s_type == 1)
			{
				if (auto at = Tunables::Get<int>(index))
				{
					s_int = *at;
					s_readOk = true;
				}
			}
			else
			{
				if (auto at = Tunables::Get<bool>(index))
				{
					s_bool = *at;
					s_readOk = true;
				}
			}
		}
	}

	std::shared_ptr<Category> BuildTunablesMenu()
	{
		LoadNames();

		auto menu = std::make_shared<Category>("Tunables");
		auto status = std::make_shared<Group>("Registry");
		auto editor = std::make_shared<Group>("Value");

		status->AddItem(std::make_unique<ImGuiItem>([] {
			const bool loaded = Tunables::Loaded();
			ImGui::Text("table      %s", loaded ? "loaded" : "not loaded");
			ImGui::Text("records    %zu", Tunables::Size());
			ImGui::Text("named      %s", s_failed ? "csv missing" : std::to_string(s_rows.size()).c_str());
			ImGui::Text("globals    %s", Pointers.ScriptGlobals ? "up" : "not resolved");
		}));

		editor->AddItem(std::make_unique<ImGuiItem>([] {
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##tunablefilter", "MAX_HEALTH, CASH, CARMOD_...", s_filter,
			                         sizeof(s_filter));

			ImGui::BeginChild("##tunablelist", ImVec2(0, 300), false);

			int shown = 0;
			for (int i = 0; i < static_cast<int>(s_rows.size()) && shown < 400; ++i)
			{
				const auto& row = s_rows[i];
				if (s_filter[0] && row.Name.find(s_filter) == std::string::npos)
					continue;

				++shown;
				char label[160];
				std::snprintf(label, sizeof(label), "%s##%d", row.Name.c_str(), i);
				if (ImGui::Selectable(label, i == s_selected))
				{
					s_selected = i;
					ReadSelected();
				}
			}

			if (shown == 0)
				ImGui::TextUnformatted(s_loaded ? "no match" : "names not loaded");

			ImGui::EndChild();

			if (s_selected < 0 || s_selected >= static_cast<int>(s_rows.size()))
				return;

			const auto& row = s_rows[s_selected];
			ImGui::Separator();
			ImGui::Text("%s", row.Name.c_str());
			ImGui::Text("hash 0x%08X   index 0x%X", row.Hash, row.Index);

			const char* types[] = {"float", "int", "bool"};
			ImGui::SetNextItemWidth(120);
			if (ImGui::Combo("##type", &s_type, types, 3))
				ReadSelected();

			if (s_type == 0)
				ImGui::InputFloat("##f", &s_float, 0.0f, 0.0f, "%.6f");
			else if (s_type == 1)
				ImGui::InputInt("##i", &s_int);
			else
				ImGui::Checkbox("##b", &s_bool);

			ImGui::Text("current  %s", s_readOk ? "read" : "unreadable");

			if (ImGui::Button("Read", ImVec2(90, 0)))
				ReadSelected();
			ImGui::SameLine();

			if (ImGui::Button("Apply", ImVec2(90, 0)))
			{
				bool ok = false;
				if (s_type == 0)
					ok = Tunables::Set<float>(row.Index, s_float);
				else if (s_type == 1)
					ok = Tunables::Set<int>(row.Index, s_int);
				else
					ok = Tunables::Set<bool>(row.Index, s_bool);

				if (!ok)
					Notifications::Show("Tunables", "Index did not resolve. In a session?",
					                    NotificationType::Warning);
			}
		}));

		menu->AddItem(status);
		menu->AddItem(editor);
		return menu;
	}
}
