#include "core/commands/LoopedCommand.hpp"
#include "core/util/Joaat.hpp"
#include "game/backend/NetFx.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"
#include "types/pad/ControllerInputs.hpp"

#include <algorithm>
#include <chrono>

namespace BnnyMenu::Features
{
	// Walk on water: the ped is pinned to the surface and vertical velocity is
	// zeroed while the horizontal momentum is kept.
	class WalkOnWater : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		virtual void OnTick() override
		{
			auto ped = Self::GetPed();
			if (!ped || ped.GetVehicle())
				return;

			const int handle = ped.GetHandle();
			if (!ENTITY::IS_ENTITY_IN_WATER(handle))
				return;

			const auto pos = ped.GetPosition();
			float waterHeight = 0.f;
			if (!WATER::GET_WATER_HEIGHT(pos.x, pos.y, pos.z, &waterHeight))
				return;

			if (pos.z >= waterHeight + 0.15f)
				return;

			const auto vel = ped.GetVelocity();
			ENTITY::SET_ENTITY_COORDS_NO_OFFSET(handle, pos.x, pos.y, waterHeight + 0.15f, false, false, false);
			ENTITY::SET_ENTITY_VELOCITY(handle, vel.x, vel.y, 0.f);
		}
	};

	// Rocket man: holding jump adds lift while airborne.
	class RocketMan : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		virtual void OnTick() override
		{
			auto ped = Self::GetPed();
			if (!ped)
				return;

			const int handle = ped.GetHandle();
			if (PED::IS_PED_IN_ANY_VEHICLE(handle, true))
				return;

			if (!PAD::IS_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_JUMP))
				return;

			auto vel = ped.GetVelocity();
			if (vel.z >= 12.f)
				return;

			vel.z = std::min(vel.z + 0.7f, 12.f);
			ENTITY::SET_ENTITY_VELOCITY(handle, vel.x, vel.y, vel.z);
		}
	};

	class DrunkWalk : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		virtual void OnTick() override
		{
			auto ped = Self::GetPed();
			if (ped)
				AUDIO::SET_PED_IS_DRUNK(ped.GetHandle(), true);
		}

		virtual void OnDisable() override
		{
			auto ped = Self::GetPed();
			if (ped)
				AUDIO::SET_PED_IS_DRUNK(ped.GetHandle(), false);
		}
	};

	// Explosive punch: an unarmed melee swing spawns a networked blast at the
	// fist. Vehicle detonation, so other clients see it.
	class ExplosivePunch : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::chrono::steady_clock::time_point m_LastPunch{};

		virtual void OnTick() override
		{
			auto ped = Self::GetPed();
			if (!ped)
				return;

			const int handle = ped.GetHandle();
			if (PED::IS_PED_IN_ANY_VEHICLE(handle, true))
				return;

			if (ped.GetCurrentWeapon() != "WEAPON_UNARMED"_J)
				return;

			if (!PAD::IS_CONTROL_JUST_PRESSED(0, (int)ControllerInputs::INPUT_ATTACK))
				return;

			const auto now = std::chrono::steady_clock::now();
			if (now - m_LastPunch < std::chrono::milliseconds(500))
				return;

			m_LastPunch = now;

			const auto pos = ped.GetPosition();
			const auto fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(handle);
			NetFx::ExplosionAt({pos.x + fwd.x * 1.5f, pos.y + fwd.y * 1.5f, pos.z + 0.6f});
		}
	};

	// Ped spin: hold Ctrl to rotate the model in place.
	class PedSpin : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		virtual void OnTick() override
		{
			auto ped = Self::GetPed();
			if (!ped)
				return;

			const int handle = ped.GetHandle();
			if (PED::IS_PED_IN_ANY_VEHICLE(handle, true))
				return;

			if (!PAD::IS_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_DUCK))
				return;

			ENTITY::SET_ENTITY_HEADING(handle, ENTITY::GET_ENTITY_HEADING(handle) + 20.f);
		}
	};

	static WalkOnWater _WalkOnWater{"walkonwater", "Walk On Water", "The ped stands on the water surface."};
	static RocketMan _RocketMan{"rocketman", "Rocket Man", "Hold jump to fly upward."};
	static DrunkWalk _DrunkWalk{"drunk", "Drunk Walk", "The ped walks like they are drunk."};
	static ExplosivePunch _ExplosivePunch{"explosivepunch", "Explosive Punch", "An unarmed punch spawns a networked explosion."};
	static PedSpin _PedSpin{"pedspin", "Ped Spin", "Hold Ctrl to spin the ped in place."};
}
