#include "core/commands/Command.hpp"
#include "core/commands/FloatCommand.hpp"
#include "core/commands/LoopedCommand.hpp"
#include "game/backend/NetFx.hpp"
#include "game/backend/Self.hpp"
#include "game/gta/Natives.hpp"
#include "types/pad/ControllerInputs.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace BnnyMenu::Features
{
	static constexpr float kDegToRad = 0.017453292f;
	static constexpr float kRadToDeg = 57.29578f;

	static FloatCommand _VehicleFlySpeed{"vehicleflyspeed", "Fly Speed", "Top speed of the flying car, metres per second", 5.0f, 120.0f, 45.0f};

	static rage::fvector3 CameraForward()
	{
		const auto rot   = CAMERA::GET_GAMEPLAY_CAM_ROT(2);
		const float pitch = rot.x * kDegToRad;
		const float yaw   = rot.z * kDegToRad;
		return {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
	}

	static void RestorePhysics(Vehicle vehicle)
	{
		if (!vehicle)
			return;

		const int handle = vehicle.GetHandle();
		ENTITY::SET_ENTITY_HAS_GRAVITY(handle, true);
		ENTITY::SET_ENTITY_ANGULAR_VELOCITY(handle, 0.f, 0.f, 0.f);
		VEHICLE::SET_VEHICLE_GRAVITY(handle, true);
		VEHICLE::SET_VEHICLE_STRONG(handle, false);
		VEHICLE::SET_VEHICLE_UNDRIVEABLE(handle, false);
		VEHICLE::SET_VEHICLE_STEER_BIAS(handle, 0.f);
		VEHICLE::SET_SPECIAL_FLIGHT_MODE_TARGET_RATIO(handle, 0.f);

		// A vehicle left in its own submarine mode goes back to car mode, so
		// the next toggle starts from the road.
		if (VEHICLE::IS_VEHICLE_IN_SUBMARINE_MODE(handle))
			VEHICLE::TRANSFORM_TO_CAR(handle, true);
	}

	static float Axis(ControllerInputs negative, ControllerInputs positive)
	{
		float value = 0.f;
		if (PAD::IS_CONTROL_PRESSED(0, (int)positive))
			value += 1.f;
		if (PAD::IS_CONTROL_PRESSED(0, (int)negative))
			value -= 1.f;
		return value;
	}

	// The loops run on the script thread, once a frame. Every rate below is
	// degrees or metres per second; the frame time turns it into the step this
	// tick actually applies. Clamped so a hitch cannot throw the hull.
	static float FrameTime()
	{
		return std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.05f);
	}

	// Steering read from the vehicle move axis. It is the control the game
	// itself steers a car, a boat and the submarine with, so the script turns
	// on the same key the player already holds. The per-side controls are the
	// keyboard fallback. Positive is right.
	static float Steer()
	{
		const float axis = PAD::GET_CONTROL_NORMAL(0, (int)ControllerInputs::INPUT_VEH_MOVE_LR);
		if (std::fabs(axis) > 0.05f)
			return axis;

		if (PAD::IS_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_MOVE_RIGHT_ONLY))
			return 1.f;

		if (PAD::IS_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_MOVE_LEFT_ONLY))
			return -1.f;

		return 0.f;
	}

	// GTA's Z rotation grows counter-clockwise, so a right-hand turn subtracts
	// from the heading. Wrap into [0, 360) so the rotation setter and the sync
	// writer both receive the range they expect.
	static float AddHeading(float yaw, float delta)
	{
		float out = std::fmod(yaw + delta, 360.f);
		return out < 0.f ? out + 360.f : out;
	}

	// Forward vector for a heading, built here so the thrust below uses the
	// same angle the hull was just set to. Heading 0 points to +Y and the
	// angle grows towards -X.
	static rage::fvector3 HeadingForward(float yaw)
	{
		const float rad = yaw * kDegToRad;
		return {-std::sin(rad), std::cos(rad), 0.f};
	}

	// A boat floats and steers with its own rudder, so the toggle leaves it
	// to the game.
	static bool IsRealBoat(Vehicle veh)
	{
		return VEHICLE::IS_THIS_MODEL_A_BOAT(veh.GetModel());
	}

	// The Stromberg and the Toreador are submarine cars: they carry the
	// transform and the submerged handling.
	static bool IsSubmarineCar(Vehicle veh)
	{
		const auto model = veh.GetModel();
		return model == "stromberg"_J || model == "toreador"_J;
	}

	// The Deluxo and the Oppressor Mk II carry the flight handling, so the
	// hover is the game's own.
	static bool HasFlightHandling(Vehicle veh)
	{
		const auto model = veh.GetModel();
		return model == "deluxo"_J || model == "oppressor2"_J;
	}

	// Water under the hull, and the surface height in the same call. The gate
	// and the buoyancy share this number, so the car cannot be held over dry
	// land by a stale water flag.
	static bool OverWater(Vehicle veh, float& surface)
	{
		const auto pos = veh.GetPosition();
		return WATER::GET_WATER_HEIGHT(pos.x, pos.y, pos.z, &surface);
	}

	static bool OverWater(Vehicle veh)
	{
		float surface = 0.f;
		return OverWater(veh, surface);
	}

	// Flight: the car takes the camera's pitch and yaw and is driven along its
	// own nose. Space climbs, Ctrl dives, W/S set the target speed.
	class VehicleFly : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		Vehicle m_Vehicle{nullptr};
		float m_Speed = 0.f;

		virtual void OnDisable() override
		{
			RestorePhysics(m_Vehicle);
			m_Vehicle = nullptr;
			m_Speed   = 0.f;
		}

		virtual void OnTick() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
			{
				if (m_Vehicle)
				{
					RestorePhysics(m_Vehicle);
					m_Vehicle = nullptr;
				}

				m_Speed = 0.f;
				return;
			}

			if (m_Vehicle && m_Vehicle != veh)
			{
				RestorePhysics(m_Vehicle);
				m_Speed = 0.f;
			}

			m_Vehicle = veh;

			const int handle = veh.GetHandle();

			ENTITY::SET_ENTITY_HAS_GRAVITY(handle, false);
			VEHICLE::SET_VEHICLE_GRAVITY(handle, false);
			VEHICLE::SET_VEHICLE_STRONG(handle, true);
			VEHICLE::SET_VEHICLE_UNDRIVEABLE(handle, false);
			VEHICLE::SET_VEHICLE_ENGINE_ON(handle, true, true, true);

			PAD::DISABLE_CONTROL_ACTION(0, (int)ControllerInputs::INPUT_VEH_HANDBRAKE, true);
			PAD::DISABLE_CONTROL_ACTION(0, (int)ControllerInputs::INPUT_VEH_DUCK, true);

			const auto rot = CAMERA::GET_GAMEPLAY_CAM_ROT(2);
			ENTITY::SET_ENTITY_ANGULAR_VELOCITY(handle, 0.f, 0.f, 0.f);
			veh.SetRotation({rot.x, 0.f, rot.z});

			const float top = _VehicleFlySpeed.GetState();

			if (PAD::IS_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_ACCELERATE))
				m_Speed = std::min(m_Speed + top * 0.06f, top);

			if (PAD::IS_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_BRAKE))
				m_Speed = std::max(m_Speed - top * 0.06f, 0.f);

			if (m_Speed > 0.1f)
				VEHICLE::SET_VEHICLE_FORWARD_SPEED(handle, m_Speed);

			auto vel = veh.GetVelocity();

			if (PAD::IS_DISABLED_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_HANDBRAKE))
				vel.z += 0.9f;

			if (PAD::IS_DISABLED_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_DUCK))
				vel.z -= 0.9f;

			vel.z = std::clamp(vel.z, -25.f, 25.f);
			ENTITY::SET_ENTITY_VELOCITY(handle, vel.x, vel.y, vel.z);
		}
	};

	// Boat: hull pinned to the surface, throttle on W/S, steering on A/D with a
	// yaw rate that scales with speed. The car keeps its own heading and the
	// buoyancy is applied after the throttle so the two do not overwrite.
	class VehicleBoat : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		Vehicle m_Vehicle{nullptr};
		float m_Speed = 0.f;

		virtual void OnDisable() override
		{
			RestorePhysics(m_Vehicle);
			m_Vehicle = nullptr;
			m_Speed   = 0.f;
		}

		virtual void OnTick() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
			{
				if (m_Vehicle)
				{
					RestorePhysics(m_Vehicle);
					m_Vehicle = nullptr;
				}

				m_Speed = 0.f;
				return;
			}

			const int handle = veh.GetHandle();

			if (IsRealBoat(veh))
			{
				if (m_Vehicle && m_Vehicle != veh)
					RestorePhysics(m_Vehicle);

				m_Vehicle = nullptr;
				m_Speed = 0.f;
				return;
			}

			float surface = 0.f;
			if (!OverWater(veh, surface))
			{
				if (m_Vehicle)
				{
					RestorePhysics(m_Vehicle);
					m_Vehicle = nullptr;
				}

				m_Speed = 0.f;
				return;
			}

			if (m_Vehicle && m_Vehicle != veh)
			{
				RestorePhysics(m_Vehicle);
				m_Speed = 0.f;
			}

			m_Vehicle = veh;

			VEHICLE::SET_VEHICLE_ENGINE_ON(handle, true, true, true);
			VEHICLE::SET_VEHICLE_UNDRIVEABLE(handle, false);
			VEHICLE::SET_VEHICLE_ENGINE_HEALTH(handle, 1000.f);
			VEHICLE::SET_VEHICLE_BODY_HEALTH(handle, 1000.f);

			// Throttle: a boat ramps, it does not snap to a velocity.
			const float throttle = Axis(ControllerInputs::INPUT_VEH_BRAKE, ControllerInputs::INPUT_VEH_ACCELERATE);
			if (throttle > 0.f)
				m_Speed = std::min(m_Speed + 0.35f, 22.f);
			else if (throttle < 0.f)
				m_Speed = std::max(m_Speed - 0.25f, -8.f);
			else
				m_Speed *= 0.985f;

			const auto pos = veh.GetPosition();

			// Steering: right turns the hull clockwise, which lowers the Z
			// rotation. The rate grows with way on the hull, 95°/s at speed.
			const float steer = Steer();
			const float speedFactor = std::clamp(std::fabs(m_Speed) / 14.f, 0.25f, 1.f);
			const float yaw = AddHeading(veh.GetRotation(2).z, -steer * 95.f * speedFactor * FrameTime());

			// The bias is added to the player's own input and its sign is the
			// opposite of the axis: -1 is full right, 1 is full left.
			VEHICLE::SET_VEHICLE_STEER_BIAS(handle, -steer * 0.5f);
			ENTITY::SET_ENTITY_ANGULAR_VELOCITY(handle, 0.f, 0.f, 0.f);
			ENTITY::SET_ENTITY_HEADING(handle, yaw);

			// Thrust along the heading the hull was just given, then buoyancy
			// on top of it.
			const auto forward = HeadingForward(yaw);
			auto vel = veh.GetVelocity();
			vel.x = forward.x * m_Speed;
			vel.y = forward.y * m_Speed;
			vel.z = std::clamp((surface + 0.45f - pos.z) * 4.f, -4.f, 4.f);

			ENTITY::SET_ENTITY_VELOCITY(handle, vel.x, vel.y, vel.z);
		}
	};

	// Submarine: the Stromberg's sub mode. Gravity off, depth free, the nose
	// follows the camera pitch so looking down and holding W dives, A/D yaw the
	// hull, Space/Ctrl trim the depth without moving the nose.
	class VehicleSub : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		Vehicle m_Vehicle{nullptr};
		float m_Speed = 0.f;
		float m_Pitch = 0.f;

		virtual void OnDisable() override
		{
			RestorePhysics(m_Vehicle);
			m_Vehicle = nullptr;
			m_Speed   = 0.f;
			m_Pitch   = 0.f;
		}

		virtual void OnTick() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
			{
				if (m_Vehicle)
				{
					RestorePhysics(m_Vehicle);
					m_Vehicle = nullptr;
				}

				m_Speed = 0.f;
				m_Pitch = 0.f;
				return;
			}

			const int handle = veh.GetHandle();

			// A Stromberg or a Toreador has its own submarine mode. The game
			// does the transform, the buoyancy and the rudder, so the script
			// asks for the transform and leaves the pad to the game.
			if (IsSubmarineCar(veh))
			{
				if (m_Vehicle && m_Vehicle != veh)
					RestorePhysics(m_Vehicle);

				m_Vehicle = veh;
				m_Speed = 0.f;
				m_Pitch = 0.f;

				if (!VEHICLE::IS_VEHICLE_IN_SUBMARINE_MODE(handle))
					VEHICLE::TRANSFORM_TO_SUBMARINE(handle, false);

				return;
			}

			if (!OverWater(veh))
			{
				if (m_Vehicle)
				{
					RestorePhysics(m_Vehicle);
					m_Vehicle = nullptr;
				}

				m_Speed = 0.f;
				m_Pitch = 0.f;
				return;
			}

			if (m_Vehicle && m_Vehicle != veh)
			{
				RestorePhysics(m_Vehicle);
				m_Speed = 0.f;
				m_Pitch = 0.f;
			}

			m_Vehicle = veh;

			ENTITY::SET_ENTITY_HAS_GRAVITY(handle, false);
			VEHICLE::SET_VEHICLE_GRAVITY(handle, false);
			VEHICLE::SET_VEHICLE_STRONG(handle, true);
			VEHICLE::SET_VEHICLE_UNDRIVEABLE(handle, false);
			VEHICLE::SET_VEHICLE_ENGINE_ON(handle, true, true, true);
			VEHICLE::SET_VEHICLE_ENGINE_HEALTH(handle, 1000.f);
			VEHICLE::SET_VEHICLE_BODY_HEALTH(handle, 1000.f);

			PAD::DISABLE_CONTROL_ACTION(0, (int)ControllerInputs::INPUT_VEH_HANDBRAKE, true);
			PAD::DISABLE_CONTROL_ACTION(0, (int)ControllerInputs::INPUT_VEH_DUCK, true);

			// Nose follows the camera, smoothed so the hull does not snap.
			const auto cam = CAMERA::GET_GAMEPLAY_CAM_ROT(2);
			const float targetPitch = std::clamp(cam.x, -65.f, 65.f);
			m_Pitch += std::clamp(targetPitch - m_Pitch, -3.f, 3.f);

			// Yaw: right lowers the heading, 120°/s, held independent of the
			// nose so a dive still steers.
			const float steer = Steer();
			const float yaw = AddHeading(veh.GetRotation(2).z, -steer * 120.f * FrameTime());

			VEHICLE::SET_VEHICLE_STEER_BIAS(handle, -steer * 0.5f);
			ENTITY::SET_ENTITY_ANGULAR_VELOCITY(handle, 0.f, 0.f, 0.f);
			ENTITY::SET_ENTITY_ROTATION(handle, m_Pitch, 0.f, yaw, 2, true);

			// Thrust along the nose; W drives, S backs out.
			const float throttle = Axis(ControllerInputs::INPUT_VEH_BRAKE, ControllerInputs::INPUT_VEH_ACCELERATE);
			if (throttle > 0.f)
				m_Speed = std::min(m_Speed + 0.3f, 28.f);
			else if (throttle < 0.f)
				m_Speed = std::max(m_Speed - 0.25f, -10.f);
			else
				m_Speed *= 0.99f;

			auto vel = veh.GetVelocity();
			const auto forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(handle);
			vel.x = forward.x * m_Speed;
			vel.y = forward.y * m_Speed;
			vel.z = forward.z * m_Speed;

			// Depth trim: Space up, Ctrl down, no nose change.
			if (PAD::IS_DISABLED_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_HANDBRAKE))
				vel.z += 1.1f;

			if (PAD::IS_DISABLED_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_DUCK))
				vel.z -= 1.1f;

			vel.z = std::clamp(vel.z, -30.f, 30.f);
			ENTITY::SET_ENTITY_VELOCITY(handle, vel.x, vel.y, vel.z);
		}
	};

	// Deluxo: flat hover, altitude held on Space/Ctrl, W/S thrust, A/D yaw.
	// The hull stays level and turns in place, which is the hover-car feel.
	class VehicleDeluxo : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		Vehicle m_Vehicle{nullptr};
		float m_Altitude = 3.0f;
		float m_Speed = 0.f;

		virtual void OnDisable() override
		{
			RestorePhysics(m_Vehicle);
			m_Vehicle = nullptr;
			m_Speed   = 0.f;
		}

		virtual void OnTick() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
			{
				if (m_Vehicle)
				{
					RestorePhysics(m_Vehicle);
					m_Vehicle = nullptr;
				}

				m_Speed = 0.f;
				return;
			}

			if (m_Vehicle && m_Vehicle != veh)
			{
				RestorePhysics(m_Vehicle);
				m_Speed = 0.f;
			}

			m_Vehicle = veh;

			const int handle = veh.GetHandle();

			// A Deluxo or an Oppressor Mk II carries the flight handling. One
			// target ratio lifts it and the pad flies it, which is how the
			// real car behaves. Every other car gets the scripted hover.
			if (HasFlightHandling(veh))
			{
				VEHICLE::SET_SPECIAL_FLIGHT_MODE_ALLOWED(handle, true);
				VEHICLE::SET_SPECIAL_FLIGHT_MODE_TARGET_RATIO(handle, 1.0f);
				VEHICLE::SET_SPECIAL_FLIGHT_MODE_RATIO(handle, 1.0f);
				return;
			}

			ENTITY::SET_ENTITY_HAS_GRAVITY(handle, false);
			VEHICLE::SET_VEHICLE_GRAVITY(handle, false);
			VEHICLE::SET_VEHICLE_STRONG(handle, true);
			VEHICLE::SET_VEHICLE_ENGINE_ON(handle, true, true, false);

			PAD::DISABLE_CONTROL_ACTION(0, (int)ControllerInputs::INPUT_VEH_HANDBRAKE, true);
			PAD::DISABLE_CONTROL_ACTION(0, (int)ControllerInputs::INPUT_VEH_DUCK, true);

			// Altitude: hold to climb or sink, release to hold.
			if (PAD::IS_DISABLED_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_HANDBRAKE))
				m_Altitude = std::min(m_Altitude + 0.35f, 120.f);

			if (PAD::IS_DISABLED_CONTROL_PRESSED(0, (int)ControllerInputs::INPUT_VEH_DUCK))
				m_Altitude = std::max(m_Altitude - 0.35f, 1.f);

			// Heading: the Deluxo turns in place while hovering. Right lowers
			// the heading, 110°/s, applied as a heading so the hull stays level.
			const float steer = Steer();
			const float yaw = AddHeading(veh.GetRotation(2).z, -steer * 110.f * FrameTime());

			VEHICLE::SET_VEHICLE_STEER_BIAS(handle, -steer * 0.5f);
			ENTITY::SET_ENTITY_ANGULAR_VELOCITY(handle, 0.f, 0.f, 0.f);
			ENTITY::SET_ENTITY_HEADING(handle, yaw);

			// Thrust: ramps to the target and coasts down.
			const float throttle = Axis(ControllerInputs::INPUT_VEH_BRAKE, ControllerInputs::INPUT_VEH_ACCELERATE);
			const float target = throttle > 0.f ? 55.f : (throttle < 0.f ? -15.f : 0.f);
			m_Speed += (target - m_Speed) * (throttle != 0.f ? 0.04f : 0.03f);

			const auto forward = HeadingForward(yaw);
			auto vel = veh.GetVelocity();
			vel.x = forward.x * m_Speed;
			vel.y = forward.y * m_Speed;

			const float height = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(handle);
			vel.z = std::clamp((m_Altitude - height) * 1.2f, -2.5f, 2.5f);

			ENTITY::SET_ENTITY_VELOCITY(handle, vel.x, vel.y, vel.z);
		}
	};

	class HornJump : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		virtual void OnTick() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
				return;

			if (!PAD::IS_CONTROL_JUST_PRESSED(0, (int)ControllerInputs::INPUT_VEH_HORN))
				return;

			auto vel = veh.GetVelocity();
			vel.z    = std::max(vel.z, 0.f) + 9.f;
			ENTITY::SET_ENTITY_VELOCITY(veh.GetHandle(), vel.x, vel.y, vel.z);
		}
	};

	// Missiles: horn fires a networked explosion where the camera points. The
	// blast is a vehicle detonation, so it travels to every client.
	class CarMissile : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		std::chrono::steady_clock::time_point m_LastFire{};

		virtual void OnTick() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
				return;

			if (!PAD::IS_CONTROL_JUST_PRESSED(0, (int)ControllerInputs::INPUT_VEH_HORN))
				return;

			const auto now = std::chrono::steady_clock::now();
			if (now - m_LastFire < std::chrono::milliseconds(400))
				return;

			m_LastFire = now;

			const auto cam = CAMERA::GET_GAMEPLAY_CAM_COORD();
			const auto dir = CameraForward();
			NetFx::ExplosionAt({cam.x + dir.x * 90.f, cam.y + dir.y * 90.f, cam.z + dir.z * 90.f});
		}
	};

	class CarFlip : public Command
	{
		using Command::Command;

		virtual void OnCall() override
		{
			auto veh = Self::GetVehicle();
			if (!veh)
				return;

			const int handle = veh.GetHandle();
			const auto pos   = veh.GetPosition();
			const auto rot   = veh.GetRotation(2);

			ENTITY::SET_ENTITY_ANGULAR_VELOCITY(handle, 0.f, 0.f, 0.f);
			ENTITY::SET_ENTITY_ROTATION(handle, 0.f, 0.f, rot.z, 2, true);
			ENTITY::SET_ENTITY_COORDS_NO_OFFSET(handle, pos.x, pos.y, pos.z + 1.5f, false, false, false);
			VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(handle, 1.0f);
		}
	};

	class LowGravity : public LoopedCommand
	{
		using LoopedCommand::LoopedCommand;

		virtual void OnTick() override
		{
			MISC::SET_GRAVITY_LEVEL(1);
		}

		virtual void OnDisable() override
		{
			MISC::SET_GRAVITY_LEVEL(0);
		}
	};

	static VehicleFly _VehicleFly{"vehiclefly", "Fly Vehicle", "The car flies where the camera points. Space up, Ctrl down, W/S change speed."};
	static VehicleBoat _VehicleBoat{"vehicleboat", "Drive On Water", "Puts any road car on the water surface: W/S throttle, A/D steer. A real boat keeps its own handling."};
	static VehicleSub _VehicleSub{"vehiclesub", "Submarine Mode", "Dives any car: nose follows the camera, W/S drive, A/D turn, Space/Ctrl trim depth. A Stromberg or Toreador uses its own submarine mode."};
	static VehicleDeluxo _VehicleDeluxo{"vehicledeluxo", "Deluxo Mode", "Hovers any car: Space/Ctrl set altitude, W/S fly, A/D turn. A Deluxo or Oppressor Mk II uses its own flight mode."};
	static HornJump _HornJump{"hornjump", "Horn Jump", "The car jumps when you sound the horn."};
	static CarMissile _CarMissile{"carmissile", "Horn Missiles", "The horn fires a networked rocket explosion where the camera points."};
	static CarFlip _CarFlip{"carflip", "Flip Upright", "Puts the car back on its wheels."};
	static LowGravity _LowGravity{"lowgravity", "Low Gravity", "Reduces world gravity."};
}
