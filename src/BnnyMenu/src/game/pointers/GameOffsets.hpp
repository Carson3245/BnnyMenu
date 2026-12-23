#pragma once
// GameOffsets.hpp - GTA V Enhanced / GTA Online offset data.
//
// The menu's own types (fwEntity, CEntity, CPedFactory, ...) already carry the
// struct layouts with static_asserts. What is not in the tree is the set of
// global addresses and the raw field offsets that read memory without going
// through a virtual call. That is what lives here, in one place, so a patch day
// is one file and not thirty.
//
// Every global has two sources: a signature and a build-indexed RVA. The
// signature wins; the RVA is the fallback when a pattern stops matching, which
// is what happens on the first launch after a title update. A value from the
// table is marked as such, so a feature can refuse to run on an unverified
// address instead of writing to whatever happened to be there.

#include <cstdint>
#include <cstddef>

namespace BnnyMenu::Offsets
{
	// ---------------------------------------------------------------- builds --
	// Build numbers as reported by the game. RVAs are from the module base.
	//
	// Edition matters and was wrong here until now. 2699–3407 are **FiveM**
	// (`GTA5.exe`, the legacy binary): the public thread that publishes them
	// says so in its own opening line, and none of its five patterns occurs in
	// `GTA5_Enhanced.exe`. Probing its 3258 row against a 1158.13 dump returns
	// code bytes at four of five offsets. 3570 and 3751 come from Enhanced
	// tables and are candidates only — neither has been confirmed on this image.
	//
	// Only rows marked Enhanced are usable by this menu, and only after
	// Resolve() has been wired and the pointer behind each one dereferenced.
	enum class Edition
	{
		FiveM,
		Enhanced,
	};

	struct Build
	{
		std::uint32_t Number;
		Edition Game;
		std::uint32_t World;
		std::uint32_t ReplayInterface;
		std::uint32_t Viewport;
		std::uint32_t Camera;
		std::uint32_t BlipList;
	};

	inline constexpr Build Builds[] = {
	    {3258, Edition::FiveM, 0x25B14B0, 0x1FBD4F0, 0x201DBA0, 0x201E7D0, 0x2023400},
	    {3323, Edition::FiveM, 0x25C15B0, 0x1F85458, 0x202DC50, 0x201E7D0, 0x0000000},
	    {3407, Edition::FiveM, 0x25D7108, 0x1F9A9D8, 0x0000000, 0x0000000, 0x0000000},
	    {3570, Edition::Enhanced, 0x25EC580, 0x1FB0418, 0x2058BA0, 0x2059778, 0x2061870},
	    {3751, Edition::Enhanced, 0x2603908, 0x1FC38A8, 0x206C060, 0x206D1C0, 0x206D600},
	};

	inline constexpr std::uint32_t NewestBuild = 3751;

	// ------------------------------------------------------------ signatures --
	// `DispAt` is the offset of the 4-byte RIP displacement inside the match,
	// `EndAt` the offset of the byte after the instruction. Seven-byte
	// `mov reg,[rip+x]` and `lea reg,[rip+x]` are 3 and 7 respectively.
	struct Site
	{
		const char* Name;
		const char* Pattern;
		std::int32_t DispAt;
		std::int32_t EndAt;
	};

	inline constexpr Site Sites[] = {
	    {"World", "48 8B 05 ? ? ? ? 48 8B 48 08 48 85 C9 74 52 8B 81", 3, 7},
	    {"ReplayInterface", "48 8B 05 ? ? ? ? 66 89 0D ? ? ? ? 4C 89 2C D0", 3, 7},
	    {"Viewport", "48 8B 15 ? ? ? ? 48 8D 2D ? ? ? ? 48 8B CD", 3, 7},
	    {"Camera", "48 8B 05 ? ? ? ? 48 8B 98 ? ? ? ? EB", 3, 7},
	    {"BlipList", "4C 8D 05 ? ? ? ? 0F B7 C1", 3, 7},
	};

	// ---------------------------------------------------------------- globals --
	// Filled by Resolve(). A null entry means neither source produced a value.
	struct Globals
	{
		std::uintptr_t World;
		std::uintptr_t ReplayInterface;
		std::uintptr_t Viewport;
		std::uintptr_t Camera;
		std::uintptr_t BlipList;

		std::uint32_t Build;
		bool FromSignature[5]; // index follows Sites[]
		bool Valid;
	};

	inline Globals Current{};

	// ------------------------------------------------------------------ CPed --
	// Offsets inside an entity. These have not moved on Enhanced since launch;
	// the chain check in the injector verifies them every time they are read,
	// so a wrong number is a refused feature, not a crash.
	namespace Ped
	{
		inline constexpr std::ptrdiff_t Health = 0x280;       // float
		inline constexpr std::ptrdiff_t MaxHealth = 0x284;    // float
		inline constexpr std::ptrdiff_t Armor = 0x150C;       // float
		inline constexpr std::ptrdiff_t GodMode = 0x189;      // byte
		inline constexpr std::ptrdiff_t BoneList = 0x410;     // rage::fragInstNMGta*
		inline constexpr std::ptrdiff_t PlayerInfo = 0x10A8;  // CPlayerInfo*
		inline constexpr std::ptrdiff_t NetId = 0xE8;         // int32
		inline constexpr std::ptrdiff_t Vehicle = 0xD10;      // CVehicle*
		inline constexpr std::ptrdiff_t Position = 0x90;      // rage::fvector3
		inline constexpr std::ptrdiff_t Matrix = 0x60;        // rage::matrix44
		inline constexpr std::ptrdiff_t EntityType = 0x1098;  // int32
		inline constexpr std::ptrdiff_t ConfigFlags = 0x1444; // uint32
		inline constexpr std::ptrdiff_t VisibleFlag = 0x145C; // byte
		inline constexpr std::ptrdiff_t WeaponManager = 0x10B8;
		inline constexpr std::ptrdiff_t Recoil = 0x2F4;       // float
		inline constexpr std::ptrdiff_t Spread = 0x84;        // float
	}

	// -------------------------------------------------------------- CVehicle --
	namespace Vehicle
	{
		inline constexpr std::ptrdiff_t EngineHealth = 0x8E8; // float, 1000 = full
		inline constexpr std::ptrdiff_t BodyHealth = 0x878;   // float
		inline constexpr std::ptrdiff_t Petrol = 0x790;       // float
		inline constexpr std::ptrdiff_t Driver = 0xCA8;       // CPed*
		inline constexpr std::ptrdiff_t Handling = 0x960;     // CHandlingData*
		inline constexpr std::ptrdiff_t Gravity = 0xC8C;      // float
		inline constexpr std::ptrdiff_t DoorStatus = 0x13C0;  // uint32
		inline constexpr std::ptrdiff_t Wheels = 0xB78;       // CVehicleWheel**
		inline constexpr std::ptrdiff_t WheelCount = 0xB90;   // uint32
	}

	// ---------------------------------------------------------- CHandlingData --
	// Field order from handling.meta. VehicleHandling reads fMass first and
	// refuses the block when it is outside 50..100000, so a stale offset is a
	// refused edit, not a memory write.
	namespace Handling
	{
		inline constexpr std::ptrdiff_t Mass = 0x0C;             // float
		inline constexpr std::ptrdiff_t DriveForce = 0x60;       // float
		inline constexpr std::ptrdiff_t MaxFlatVel = 0x68;       // float
		inline constexpr std::ptrdiff_t BrakeForce = 0x6C;       // float
		inline constexpr std::ptrdiff_t TractionCurveMax = 0x88; // float
	}

	// -------------------------------------------------------- CReplayInterface --
	namespace Replay
	{
		inline constexpr std::ptrdiff_t VehicleInterface = 0x10;
		inline constexpr std::ptrdiff_t PedInterface = 0x18;
		inline constexpr std::ptrdiff_t PickupInterface = 0x20;
		inline constexpr std::ptrdiff_t ObjectInterface = 0x28;

		inline constexpr std::ptrdiff_t PedList = 0x100;      // CPed**, stride 0x10
		inline constexpr std::ptrdiff_t PedMax = 0x108;
		inline constexpr std::ptrdiff_t PedCount = 0x110;

		inline constexpr std::ptrdiff_t VehicleList = 0x180;  // CVehicle**, stride 0x10
		inline constexpr std::ptrdiff_t VehicleMax = 0x188;
		inline constexpr std::ptrdiff_t VehicleCount = 0x190;
	}

	namespace Viewport
	{
		inline constexpr std::ptrdiff_t Width = 0x9F0;
		inline constexpr std::ptrdiff_t Height = 0x9F4;
	}

	namespace World
	{
		inline constexpr std::ptrdiff_t LocalPlayer = 0x08;   // CPed*
	}

	// ------------------------------------------------------------------ bones --
	enum Bone : std::int32_t
	{
		Head = 0x0F9E,
		Neck = 0x0999,
		Pelvis = 0x099C,
		LeftFoot = 0x0E5C,
		RightFoot = 0x0E6B,
	};

	// The aim math needs deg-per-count, not an offset, but it belongs beside the
	// data it is used with. Calibrate per player: default 800 dpi, in-game
	// sensitivity 5, and it moves with both.
	inline constexpr float DefaultYawPerCount = 0.022f;
	inline constexpr float DefaultPitchPerCount = 0.022f;

	inline constexpr int MaxPeds = 256;
	inline constexpr int MaxVehicles = 300;

	// Resolves the globals against `base` and the image bytes. Returns true when
	// every site produced a value; sites with no value are recorded as zero and
	// marked in FromSignature so a caller can decide what it can run.
	bool Resolve(std::uintptr_t base, const std::uint8_t* image, std::size_t size,
	             std::uint32_t build);
}
