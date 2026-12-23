#include "core/commands/BoolCommand.hpp"
#include "core/commands/Commands.hpp"
#include "core/commands/FloatCommand.hpp"
#include "core/commands/LoopedCommand.hpp"
#include "core/renderer/Renderer.hpp"
#include "core/util/Joaat.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"

#include <imgui.h>

#include <cmath>
#include <mutex>
#include <vector>

namespace BnnyMenu::Features
{
	// One row of screen data per visible player. Filled on the script thread,
	// drawn on the render thread, so the vector is swapped behind a lock.
	struct ESPRow
	{
		float Left;
		float Top;
		float Right;
		float Bottom;
		float Health; // 0..1
		float Distance;
		char Name[28];
	};

	class PlayerESP : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::mutex m_Lock;
		std::vector<ESPRow> m_Rows;
		bool m_Hooked = false;

		// The native returns normalised coordinates with the origin at the top
		// left. A point behind the camera comes back as something finite but
		// far outside the box, so it is dropped rather than clamped: a clamped
		// row draws a box pinned to the edge of the screen that tracks nothing.
		static bool Project(const Vector3& world, float& x, float& y)
		{
			float sx = 0.0f, sy = 0.0f;
			if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(world.x, world.y, world.z, &sx, &sy))
				return false;
			if (!std::isfinite(sx) || !std::isfinite(sy))
				return false;
			if (sx < -0.05f || sx > 1.05f || sy < -0.05f || sy > 1.05f)
				return false;
			x = sx;
			y = sy;
			return true;
		}

		void BuildRows()
		{
			std::vector<ESPRow> rows;
			rows.reserve(32);

			auto self = Self::GetPed();
			if (!self)
				return;

			float maxDistance = 500.0f;
			if (auto* limit = Commands::GetCommand<FloatCommand>("playerespmaxdist"_J))
				maxDistance = limit->GetState();

			const Vector3 origin = ENTITY::GET_ENTITY_COORDS(self.GetHandle(), true);

			for (int player = 0; player < 32; ++player)
			{
				if (!NETWORK::NETWORK_IS_PLAYER_ACTIVE(player))
					continue;

				// `Ped` at this scope is BnnyMenu::Ped, not the native typedef, so
				// the handle is carried as int and handed to the natives as one.
				const int ped = PLAYER::GET_PLAYER_PED_SCRIPT_INDEX(player);
				if (!ped || ped == self.GetHandle())
					continue;
				if (ENTITY::IS_ENTITY_DEAD(ped, false))
					continue;

				const Vector3 feet = ENTITY::GET_ENTITY_COORDS(ped, true);
				const float dx = feet.x - origin.x;
				const float dy = feet.y - origin.y;
				const float dz = feet.z - origin.z;
				const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
				if (distance > maxDistance)
					continue;

				// SKEL_Head. The 0.2 on Z puts the point at the crown rather
				// than the neck joint, so the box sits above the head instead
				// of through it.
				const Vector3 head = PED::GET_PED_BONE_COORDS(ped, 0x796E, 0, 0, 0.2f);

				float hx, hy, fx, fy;
				if (!Project(head, hx, hy) || !Project(feet, fx, fy))
					continue;

				const float height = std::fabs(fy - hy);
				if (height < 4.0f)
					continue;
				const float width = height * 0.32f;
				const float centre = (hx + fx) * 0.5f;

				ESPRow row{};
				row.Left = centre - width * 0.5f;
				row.Right = centre + width * 0.5f;
				row.Top = hy < fy ? hy : fy;
				row.Bottom = hy < fy ? fy : hy;
				row.Distance = distance;

				const int health = ENTITY::GET_ENTITY_HEALTH(ped);
				const int maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(ped);
				row.Health = maxHealth > 0
				    ? std::clamp(static_cast<float>(health) / static_cast<float>(maxHealth), 0.0f, 1.0f)
				    : 0.0f;

				const char* name = PLAYER::GET_PLAYER_NAME(player);
				strncpy_s(row.Name, name ? name : "?", _TRUNCATE);

				rows.push_back(row);
			}

			std::lock_guard<std::mutex> guard(m_Lock);
			m_Rows.swap(rows);
		}

		void Draw()
		{
			if (!GetState())
				return;

			const ImGuiIO& io = ImGui::GetIO();
			const float w = io.DisplaySize.x;
			const float h = io.DisplaySize.y;
			ImDrawList* draw = ImGui::GetBackgroundDrawList();

			bool showName = false, showDistance = false;
			if (auto* command = Commands::GetCommand<BoolCommand>("playerespname"_J))
				showName = command->GetState();
			if (auto* command = Commands::GetCommand<BoolCommand>("playerespdistance"_J))
				showDistance = command->GetState();

			std::lock_guard<std::mutex> guard(m_Lock);
			for (const ESPRow& row : m_Rows)
			{
				const float x0 = row.Left * w;
				const float x1 = row.Right * w;
				const float y0 = row.Top * h;
				const float y1 = row.Bottom * h;

				draw->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(255, 255, 255, 190), 0.0f, 0, 1.0f);

				// Health down the left edge, green through red.
				const float barX = x0 - 5.0f;
				draw->AddRectFilled(ImVec2(barX, y0), ImVec2(barX + 3.0f, y1), IM_COL32(0, 0, 0, 160));
				const int green = static_cast<int>(255.0f * row.Health);
				const int red = 255 - green;
				draw->AddRectFilled(ImVec2(barX, y1 - (y1 - y0) * row.Health), ImVec2(barX + 3.0f, y1),
				                    IM_COL32(red, green, 40, 230));

				char label[64];
				if (showName)
					sprintf_s(label, "%s  %.0fm", row.Name, row.Distance);
				else if (showDistance)
					sprintf_s(label, "%.0fm", row.Distance);
				else
					continue;

				const ImVec2 size = ImGui::CalcTextSize(label);
				draw->AddText(ImVec2((x0 + x1) * 0.5f - size.x * 0.5f, y0 - 15.0f),
				              IM_COL32(235, 235, 235, 235), label);
			}
		}

		virtual void OnEnable() override
		{
			if (m_Hooked)
				return;

			// Priority 90: after the menu has claimed its space, and the draw
			// list is the background one, so the menu paints over every box.
			Renderer::AddRendererCallback([this] { Draw(); }, 90);
			m_Hooked = true;
		}

		virtual void OnTick() override
		{
			BuildRows();
		}

		virtual void OnDisable() override
		{
			std::lock_guard<std::mutex> guard(m_Lock);
			m_Rows.clear();
		}
	};

	static PlayerESP _PlayerESP{"playeresp", "Player ESP", "Draws a box, health bar and name over every player in the session"};
	static BoolCommand _PlayerESPName{"playerespname", "Names", "Shows the player name and distance above the box"};
	static BoolCommand _PlayerESPDistance{"playerespdistance", "Distance", "Shows only the distance above the box"};
	static FloatCommand _PlayerESPMaxDistance{"playerespmaxdist", "Max Distance", "Players further away than this are not drawn", 50.0f, 2000.0f, 500.0f};
}
