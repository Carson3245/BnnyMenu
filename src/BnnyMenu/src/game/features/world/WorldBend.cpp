#include "core/commands/Command.hpp"
#include "core/commands/LoopedCommand.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/NetFx.hpp"
#include "game/backend/Players.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Pools.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <vector>

namespace BnnyMenu::Features
{
	static constexpr float kDegToRad = 0.017453292f;
	static constexpr float kRadToDeg = 57.29578f;
	static constexpr int kMirrorCap = 80;

	// Reflects every networked vehicle, ped and object inside the radius across
	// the plane that runs through the player left-to-right. Control is taken
	// first, so the new transform is authoritative and replicates.
	static int MirrorNearbyEntities(float radius, bool vertical)
	{
		auto self = Self::GetPed();
		if (!self)
			return 0;

		const auto origin = self.GetPosition();
		const float heading = self.GetHeading() * kDegToRad;
		const rage::fvector3 right{std::cos(heading), std::sin(heading), 0.f};
		const float plane = origin.z + 30.f;
		auto own = Self::GetVehicle();

		int moved = 0;

		const auto mirror = [&](Entity ent) {
			if (moved >= kMirrorCap)
				return;

			if (!ent || ent.IsPlayer())
				return;

			if (own && ent == own)
				return;

			const auto pos = ent.GetPosition();
			const float dx = pos.x - origin.x;
			const float dy = pos.y - origin.y;

			if (dx * dx + dy * dy > radius * radius)
				return;

			if (!ent.HasControl() && !ent.RequestControl(0))
				return;

			const int handle = ent.GetHandle();
			const auto rot = ent.GetRotation(2);

			if (vertical)
			{
				ENTITY::SET_ENTITY_COORDS_NO_OFFSET(handle, pos.x, pos.y, 2.f * plane - pos.z, false, false, false);
				ENTITY::SET_ENTITY_ROTATION(handle, 180.f - rot.x, -rot.y, rot.z + 180.f, 2, true);
			}
			else
			{
				const float along = dx * right.x + dy * right.y;
				const rage::fvector3 target{pos.x - 2.f * along * right.x, pos.y - 2.f * along * right.y, pos.z};

				const float rad = rot.z * kDegToRad;
				const rage::fvector3 forward{-std::sin(rad), std::cos(rad), 0.f};
				const float dot = forward.x * right.x + forward.y * right.y;
				const rage::fvector3 reflected{forward.x - 2.f * dot * right.x, forward.y - 2.f * dot * right.y, 0.f};
				const float newHeading = std::atan2(-reflected.x, reflected.y) * kRadToDeg;

				ENTITY::SET_ENTITY_COORDS_NO_OFFSET(handle, target.x, target.y, target.z, false, false, false);
				ENTITY::SET_ENTITY_ROTATION(handle, rot.x, rot.y, newHeading, 2, true);
			}

			ent.ForceSync();
			moved++;
		};

		for (auto veh : Pools::GetVehicles())
			mirror(veh);

		for (auto ped : Pools::GetPeds())
			mirror(ped);

		for (auto obj : Pools::GetObjects())
			mirror(obj);

		return moved;
	}

	class MirrorWorld : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			const int moved = MirrorNearbyEntities(250.f, false);
			Notifications::Show("World", std::format("{} entities mirrored left to right.", moved), NotificationType::Success);
		}
	};

	class MirrorWorldLoop : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::chrono::steady_clock::time_point m_Last{};

		virtual void OnTick() override
		{
			const auto now = std::chrono::steady_clock::now();
			if (now - m_Last < std::chrono::milliseconds(2500))
				return;

			m_Last = now;
			MirrorNearbyEntities(250.f, false);
		}
	};

	class MirrorWorldVertical : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			const int moved = MirrorNearbyEntities(250.f, true);
			Notifications::Show("World", std::format("{} entities flipped into the sky.", moved), NotificationType::Success);
		}
	};

	class MirrorPlayers : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			auto self = Self::GetPed();
			if (!self)
				return;

			const auto origin = self.GetPosition();
			const float heading = self.GetHeading() * kDegToRad;
			const rage::fvector3 right{std::cos(heading), std::sin(heading), 0.f};

			int moved = 0;

			for (auto& [id, player] : Players::GetPlayers())
			{
				if (!player.IsValid() || player.IsLocal())
					continue;

				auto ped = player.GetPed();
				if (!ped)
					continue;

				const auto pos = ped.GetPosition();
				const float dx = pos.x - origin.x;
				const float dy = pos.y - origin.y;
				const float along = dx * right.x + dy * right.y;

				player.TeleportTo({pos.x - 2.f * along * right.x, pos.y - 2.f * along * right.y, pos.z});
				moved++;
			}

			Notifications::Show("World", std::format("{} players mirrored.", moved), NotificationType::Success);
		}
	};

	// Sky city: a networked upside-down copy of every nearby car, hung above the
	// player and updated every tick. This client owns the clones, so the
	// transforms replicate to the whole session.
	class SkyCity : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		struct Pair
		{
			int Source;
			int Clone;
		};

		std::vector<Pair> m_Clones;

		virtual void OnEnable() override
		{
			m_Clones.clear();

			auto self = Self::GetPed();
			if (!self)
				return;

			const auto origin = self.GetPosition();
			auto own = Self::GetVehicle();

			int created = 0;

			for (auto veh : Pools::GetVehicles())
			{
				if (created >= 16)
					break;

				if (!veh || (own && veh == own))
					continue;

				const auto pos = veh.GetPosition();
				const float dx = pos.x - origin.x;
				const float dy = pos.y - origin.y;

				if (dx * dx + dy * dy > 180.f * 180.f)
					continue;

				const auto model = veh.GetModel();
				if (!STREAMING::IS_MODEL_A_VEHICLE(model))
					continue;

				const int clone = VEHICLE::CREATE_VEHICLE(model, pos.x, pos.y, origin.z + 120.f, veh.GetHeading(), true, true, false);
				if (!clone)
					continue;

				ENTITY::SET_ENTITY_AS_MISSION_ENTITY(clone, true, true);
				ENTITY::SET_ENTITY_COLLISION(clone, false, false);
				ENTITY::SET_ENTITY_HAS_GRAVITY(clone, false);
				ENTITY::SET_ENTITY_ALPHA(clone, 180, false);
				ENTITY::SET_ENTITY_LOD_DIST(clone, 2000);
				ENTITY::FREEZE_ENTITY_POSITION(clone, true);
				VEHICLE::SET_VEHICLE_ENGINE_ON(clone, false, true, true);

				m_Clones.push_back({veh.GetHandle(), clone});
				created++;
			}
		}

		virtual void OnTick() override
		{
			if (m_Clones.empty())
				return;

			auto self = Self::GetPed();
			if (!self)
				return;

			const float plane = self.GetPosition().z + 120.f;

			for (const auto& pair : m_Clones)
			{
				if (!ENTITY::DOES_ENTITY_EXIST(pair.Source) || !ENTITY::DOES_ENTITY_EXIST(pair.Clone))
					continue;

				const auto srcPos = ENTITY::GET_ENTITY_COORDS(pair.Source, true);
				const auto srcRot = ENTITY::GET_ENTITY_ROTATION(pair.Source, 2);

				ENTITY::SET_ENTITY_COORDS_NO_OFFSET(pair.Clone, srcPos.x, srcPos.y, 2.f * plane - srcPos.z, false, false, false);
				ENTITY::SET_ENTITY_ROTATION(pair.Clone, srcRot.x + 180.f, -srcRot.y, srcRot.z, 2, true);
				ENTITY::FREEZE_ENTITY_POSITION(pair.Clone, true);
			}
		}

		virtual void OnDisable() override
		{
			for (const auto& pair : m_Clones)
			{
				if (!ENTITY::DOES_ENTITY_EXIST(pair.Clone))
					continue;

				int handle = pair.Clone;
				ENTITY::DELETE_ENTITY(&handle);
			}

			m_Clones.clear();
		}
	};

	// Every networked vehicle inside 100 m is migrated to this machine and
	// dropped on the player in a ring of 16 positions.
	class Blackhole : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			auto self = Self::GetPed();
			if (!self)
				return;

			const auto center = self.GetPosition();
			auto own = Self::GetVehicle();

			int moved = 0;

			for (auto veh : Pools::GetVehicles())
			{
				if (moved >= 32)
					break;

				if (!veh || (own && veh == own))
					continue;

				const auto pos = veh.GetPosition();
				const float dx = pos.x - center.x;
				const float dy = pos.y - center.y;
				const float dz = pos.z - center.z;

				if (dx * dx + dy * dy + dz * dz > 100.f * 100.f)
					continue;

				if (!veh.HasControl() && !veh.RequestControl(0))
					continue;

				const float angle = (moved % 16) * 0.3926991f;
				ENTITY::SET_ENTITY_COORDS_NO_OFFSET(veh.GetHandle(),
				                                    center.x + std::cos(angle) * 2.5f,
				                                    center.y + std::sin(angle) * 2.5f,
				                                    center.z + 1.5f,
				                                    false,
				                                    false,
				                                    false);
				veh.ForceSync();
				moved++;
			}

			Notifications::Show("World", std::format("{} vehicles collapsed onto you.", moved), NotificationType::Success);
		}
	};

	// Meteor shower: networked vehicle detonations in the sky around the
	// player, so the flashes and the impact are seen by every client.
	class SkyMeteors : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::chrono::steady_clock::time_point m_Last{};

		virtual void OnTick() override
		{
			auto self = Self::GetPed();
			if (!self)
				return;

			const auto now = std::chrono::steady_clock::now();
			if (now - m_Last < std::chrono::milliseconds(2500))
				return;

			m_Last = now;

			const auto center = self.GetPosition();
			const float angle = (rand() % 628) / 100.f;
			const float distance = 20.f + (rand() % 100);
			const float height = 90.f + (rand() % 60);

			NetFx::ExplosionAt({center.x + std::cos(angle) * distance, center.y + std::sin(angle) * distance, center.z + height});
		}
	};

	class RainbowWorld : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		static constexpr const char* kModifiers[] = {"underwater", "DRUGS", "damage", "spectator", "secret_camera", "Badsport", "hackercamera"};
		static constexpr const char* kWeather[]   = {"EXTRASUNNY", "CLEAR", "CLOUDS", "OVERCAST", "RAIN", "THUNDER", "SMOG", "FOGGY", "XMAS", "SNOWLIGHT", "BLIZZARD"};

		std::chrono::steady_clock::time_point m_Last{};
		std::size_t m_Index = 0;

		virtual void OnEnable() override
		{
			m_Index = 0;
		}

		virtual void OnTick() override
		{
			const auto now = std::chrono::steady_clock::now();
			if (now - m_Last < std::chrono::milliseconds(1500))
				return;

			m_Last = now;

			GRAPHICS::SET_TIMECYCLE_MODIFIER(kModifiers[m_Index % std::size(kModifiers)]);

			// Timecycle is per-client. Weather is owned by the session host, so
			// it is only pushed when this machine holds that role.
			if (NETWORK::NETWORK_IS_HOST())
				MISC::SET_WEATHER_TYPE_NOW(kWeather[m_Index % std::size(kWeather)]);

			m_Index++;
		}

		virtual void OnDisable() override
		{
			GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
		}
	};

	static MirrorWorld _MirrorWorld{"mirrorworld", "Mirror World", "Reflects every vehicle, ped and object within 250 m across your view axis. Visible to everyone."};
	static MirrorWorldLoop _MirrorWorldLoop{"mirrorloop", "Mirror World (Loop)", "Re-applies the mirror every 2.5 s. Visible to everyone."};
	static MirrorWorldVertical _MirrorWorldVertical{"mirrorworldz", "Flip World Into The Sky", "Reflects every nearby entity across a plane 30 m above you. Visible to everyone."};
	static MirrorPlayers _MirrorPlayers{"mirrorplayers", "Mirror Players", "Teleports every other player to their mirrored position across your view axis. Visible to everyone."};
	static SkyCity _SkyCity{"skycity", "Sky City", "Hangs a networked, upside-down copy of nearby cars above you. Visible to everyone."};
	static Blackhole _Blackhole{"blackhole", "Collapse Vehicles", "Pulls every networked vehicle within 100 m onto you. Visible to everyone."};
	static SkyMeteors _SkyMeteors{"skymeteors", "Meteor Shower", "Networked explosions rain down around you. Visible to everyone."};
	static RainbowWorld _RainbowWorld{"rainbowworld", "Rainbow World", "Cycles timecycle modifiers. Weather part only applies if you are session host."};
}
