#include "HandlingEditor.hpp"

#include "game/backend/Self.hpp"
#include "game/features/vehicle/VehicleHandling.hpp"
#include "game/frontend/items/Items.hpp"

namespace BnnyMenu::Submenus
{
	std::shared_ptr<Category> BuildHandlingMenu()
	{
		auto handling = std::make_shared<Category>("Handling");

		handling->AddItem(std::make_unique<ImGuiItem>([] {
			auto veh = Self::GetVehicle();
			if (!veh)
			{
				ImGui::Text("Get in a vehicle.");
				return;
			}

			static int bound = 0;
			static Features::HandlingValues values{};
			static bool readable = false;

			if (bound != veh.GetHandle())
			{
				bound = veh.GetHandle();
				readable = Features::VehicleHandling::Read(veh, values);
				Features::VehicleHandling::Capture(veh);
			}

			if (!readable)
			{
				ImGui::Text("This vehicle has no readable handling block.");
				return;
			}

			ImGui::Text("%s", veh.GetFullName().c_str());
			ImGui::TextDisabled("Local only. Other players keep their own physics.");
			ImGui::SeparatorText("Handling");

			bool changed = false;

			ImGui::SetNextItemWidth(240);
			changed |= ImGui::SliderFloat("Top Speed", &values.speed, 20.f, 400.f, "%.1f");

			ImGui::SetNextItemWidth(240);
			changed |= ImGui::SliderFloat("Acceleration", &values.acceleration, 0.05f, 3.f, "%.2f");

			ImGui::SetNextItemWidth(240);
			changed |= ImGui::SliderFloat("Traction", &values.traction, 0.2f, 6.f, "%.2f");

			ImGui::SetNextItemWidth(240);
			changed |= ImGui::SliderFloat("Brakes", &values.brakes, 0.05f, 6.f, "%.2f");

			if (changed)
				Features::VehicleHandling::Write(veh, values);

			ImGui::Spacing();
			if (ImGui::Button("Reset to Stock"))
			{
				if (Features::VehicleHandling::Reset(veh))
					Features::VehicleHandling::Read(veh, values);
			}
		}));

		return handling;
	}
}
