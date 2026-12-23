#include "VehicleHandling.hpp"
#include "game/pointers/GameOffsets.hpp"

#include <algorithm>
#include <cstdint>

namespace BnnyMenu::Features
{
	namespace
	{
		// CHandlingData field offsets, from the table in GameOffsets.hpp. The
		// order is the public handling.meta order (ikt32/GTAVHandlingEditor,
		// GTAForums). fMass is read first: a value outside 50..100000 means this
		// is not a handling block, and every call refuses instead of writing.
		constexpr std::ptrdiff_t kMass = Offsets::Handling::Mass;
		constexpr std::ptrdiff_t kDriveForce = Offsets::Handling::DriveForce;
		constexpr std::ptrdiff_t kMaxFlatVel = Offsets::Handling::MaxFlatVel;
		constexpr std::ptrdiff_t kBrakeForce = Offsets::Handling::BrakeForce;
		constexpr std::ptrdiff_t kTractionMax = Offsets::Handling::TractionCurveMax;

		constexpr float kMinMass = 50.f;
		constexpr float kMaxMass = 100000.f;

		HandlingValues g_Stock{};
		void* g_StockBlock = nullptr;
		bool g_HasStock = false;

		std::uint8_t* Block(Vehicle veh)
		{
			if (!veh)
				return nullptr;

			auto vehicle = veh.GetPointer<std::uint8_t*>();
			if (!vehicle)
				return nullptr;

			auto block = *reinterpret_cast<std::uint8_t**>(vehicle + Offsets::Vehicle::Handling);
			if (!block || reinterpret_cast<std::uintptr_t>(block) < 0x10000 ||
			    (reinterpret_cast<std::uintptr_t>(block) & 0x7) != 0)
				return nullptr;

			return block;
		}

		float* Field(std::uint8_t* block, std::ptrdiff_t offset)
		{
			return reinterpret_cast<float*>(block + offset);
		}

		bool Plausible(const HandlingValues& v)
		{
			return v.speed > 5.f && v.speed < 1000.f && v.acceleration > 0.f &&
			    v.acceleration < 20.f && v.traction > 0.f && v.traction < 20.f &&
			    v.brakes > 0.f && v.brakes < 20.f;
		}
	}

	bool VehicleHandling::Read(Vehicle veh, HandlingValues& out)
	{
		auto block = Block(veh);
		if (!block)
			return false;

		const float mass = *Field(block, kMass);
		if (mass < kMinMass || mass > kMaxMass)
			return false;

		HandlingValues values{*Field(block, kMaxFlatVel), *Field(block, kDriveForce),
		    *Field(block, kTractionMax), *Field(block, kBrakeForce)};
		if (!Plausible(values))
			return false;

		out = values;
		return true;
	}

	bool VehicleHandling::Write(Vehicle veh, const HandlingValues& values)
	{
		auto block = Block(veh);
		if (!block)
			return false;

		const float mass = *Field(block, kMass);
		if (mass < kMinMass || mass > kMaxMass)
			return false;

		const HandlingValues clamped{std::clamp(values.speed, 20.f, 400.f),
		    std::clamp(values.acceleration, 0.05f, 3.f),
		    std::clamp(values.traction, 0.2f, 6.f),
		    std::clamp(values.brakes, 0.05f, 6.f)};

		*Field(block, kMaxFlatVel) = clamped.speed;
		*Field(block, kDriveForce) = clamped.acceleration;
		*Field(block, kTractionMax) = clamped.traction;
		*Field(block, kBrakeForce) = clamped.brakes;
		return true;
	}

	bool VehicleHandling::Capture(Vehicle veh)
	{
		auto block = Block(veh);
		if (!block)
			return false;

		if (g_HasStock && g_StockBlock == block)
			return true;

		HandlingValues values{};
		if (!Read(veh, values))
			return false;

		g_Stock = values;
		g_StockBlock = block;
		g_HasStock = true;
		return true;
	}

	bool VehicleHandling::Reset(Vehicle veh)
	{
		if (!g_HasStock)
			return false;

		return Write(veh, g_Stock);
	}

	bool VehicleHandling::HasStock()
	{
		return g_HasStock;
	}

	HandlingValues VehicleHandling::Stock()
	{
		return g_Stock;
	}
}
