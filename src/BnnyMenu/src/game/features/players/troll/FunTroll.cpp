#include "core/backend/ScriptMgr.hpp"
#include "game/backend/Self.hpp"
#include "game/commands/PlayerCommand.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Vehicle.hpp"
#include "game/pointers/Pointers.hpp"

#include <cmath>

namespace BnnyMenu::Features
{
	// Teleports travel through the migration path, so every client applies the
	// new position. The player falls back down under their own physics.
	class LaunchPlayer : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (!ped)
				return;

			const auto pos = ped.GetPosition();
			player.TeleportTo({pos.x, pos.y, pos.z + 80.f});
		}
	};

	class SendToAir : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (!ped)
				return;

			const auto pos = ped.GetPosition();
			player.TeleportTo({pos.x, pos.y, pos.z + 500.f});
		}
	};

	class YeetPlayer : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (!ped)
				return;

			auto self = Self::GetPed();
			if (!self)
				return;

			const auto from = self.GetPosition();
			const auto pos  = ped.GetPosition();

			float dx = pos.x - from.x;
			float dy = pos.y - from.y;
			float length = std::sqrt(dx * dx + dy * dy);

			if (length < 1.f)
			{
				dx     = 0.f;
				dy     = 1.f;
				length = 1.f;
			}

			player.TeleportTo({pos.x + (dx / length) * 300.f, pos.y + (dy / length) * 300.f, pos.z + 40.f});
		}
	};

	// Blows up the vehicle the target is in. The net object is migrated to this
	// machine first so the death state is authoritative and syncs.
	class CarBlast : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (!ped)
				return;

			auto veh = ped.GetVehicle();
			if (!veh)
				return;

			if (!Pointers.MigrateObject)
				return;

			auto self = Self::GetPlayer();
			if (!self.IsValid())
				return;

			if (auto object = veh.GetNetworkObject())
			{
				Pointers.MigrateObject(self.GetHandle(), object, 3);
				ScriptMgr::Yield(std::chrono::milliseconds(80));
			}

			VEHICLE::EXPLODE_VEHICLE(veh.GetHandle(), true, false);
		}
	};

	// The three below are ped-state natives. They render on this client; the
	// target's own machine owns its ped state and is free to overwrite them.
	class RagdollPlayer : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (ped)
				PED::SET_PED_TO_RAGDOLL(ped.GetHandle(), 4000, 5000, 0, true, true, false);
		}
	};

	class IgnitePlayer : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (ped)
				FIRE::START_ENTITY_FIRE(ped.GetHandle());
		}
	};

	class DancePlayer : public PlayerCommand
	{
		using PlayerCommand::PlayerCommand;

		virtual void OnCall(Player player) override
		{
			auto ped = player.GetPed();
			if (ped)
				TASK::TASK_START_SCENARIO_IN_PLACE(ped.GetHandle(), "WORLD_HUMAN_PARTYING", -1, true);
		}
	};

	static LaunchPlayer _LaunchPlayer{"launchplayer", "Launch Player", "Sends the player 80 metres straight up. Visible to everyone."};
	static SendToAir _SendToAir{"sendtoair", "Send To Sky", "Sends the player 500 metres up. Visible to everyone."};
	static YeetPlayer _YeetPlayer{"yeetplayer", "Yeet Player", "Throws the player 300 metres away from you. Visible to everyone."};
	static CarBlast _CarBlast{"carblast", "Blow Up Vehicle", "Detonates the vehicle the player is in. Visible to everyone."};
	static RagdollPlayer _RagdollPlayer{"ragdollplayer", "Ragdoll", "Ragdolls the player locally."};
	static IgnitePlayer _IgnitePlayer{"igniteplayer", "Set On Fire", "Sets the player on fire locally."};
	static DancePlayer _DancePlayer{"danceplayer", "Force Dance", "Makes the player dance locally."};
}
