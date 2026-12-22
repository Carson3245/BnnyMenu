// offsets.hpp — GTA V Enhanced / GTA Online offset data.
//
// No table here is trusted on its own. Every global is located at runtime by
// signature, and the build-indexed constants are used two ways: as the answer
// when a signature misses, and as the cross-check when it hits. The struct
// offsets below the globals are the CEntity/CPed/CVehicle/replay layouts, which
// have not moved on Enhanced since launch — they still get validated by the
// chain reads in DumpGameOffsets rather than assumed.
//
// Confidence is recorded per row. `kSingle` means one public source; `kMulti`
// means the same value appears in at least two independent dumps; `kStable`
// means no build has reported a different number.
#pragma once
#include <cstdint>
#include <cstddef>

namespace gta
{
    enum Confidence : uint8_t
    {
        kNone = 0,
        kSingle,
        kMulti,
        kStable,
    };

    // Build number as reported by the game server. Enhanced builds tracked here
    // come from public dumps of the .exe; GTA Online reports its own version
    // string, so the build number is what the table keys on.
    struct BuildBases
    {
        uint32_t build;
        uintptr_t world;
        uintptr_t replay;
        uintptr_t viewport;
        uintptr_t camera;
        uintptr_t blip;
    };

    constexpr BuildBases kBases[] = {
        // 3258 — the last build with a full public dump of all five.
        {3258, 0x25B14B0, 0x1FBD4F0, 0x201DBA0, 0x201E7D0, 0x2023400},
        {3323, 0x25C15B0, 0x1F85458, 0x202DC50, 0x201E7D0, 0x0000000},
        {3407, 0x25D7108, 0x1F9A9D8, 0x0000000, 0x0000000, 0x0000000},
        {3570, 0x25EC580, 0x1FB0418, 0x2058BA0, 0x2059778, 0x2061870},
        {3751, 0x2603908, 0x1FC38A8, 0x206C060, 0x206D1C0, 0x206D600},
    };

    constexpr uint32_t kNewestBuild = 3751;

    // Signature sites. `dispAt` is the offset of the four-byte RIP displacement
    // inside the match; the displacement is measured from `endAt`, the offset of
    // the byte after the instruction. Every one of these is a `mov reg,[rip+x]`
    // or `lea reg,[rip+x]` of seven bytes, so dispAt is 3 and endAt is 7.
    struct Signature
    {
        const char* name;
        const char* pattern;
        int32_t dispAt;
        int32_t endAt;
        Confidence confidence;
    };

    constexpr Signature kSignatures[] = {
        // mov rax,[rip+x] ; mov rcx,[rax+8] ; test rcx,rcx ; je
        {"World", "48 8B 05 ? ? ? ? 48 8B 48 08 48 85 C9 74 52 8B 81", 3, 7, kMulti},
        // mov rax,[rip+x] ; mov word [rip+y],cx ; mov [rax+r8*8],r13
        {"ReplayInterface", "48 8B 05 ? ? ? ? 66 89 0D ? ? ? ? 4C 89 2C D0", 3, 7, kMulti},
        // mov rdx,[rip+x] ; lea rbp,[rip+y] ; mov rcx,rbp
        {"Viewport", "48 8B 15 ? ? ? ? 48 8D 2D ? ? ? ? 48 8B CD", 3, 7, kMulti},
        // mov rax,[rip+x] ; mov rbx,[rax+y] ; jmp
        {"Camera", "48 8B 05 ? ? ? ? 48 8B 98 ? ? ? ? EB", 3, 7, kSingle},
        // lea r8,[rip+x] ; movzx eax,cx
        {"BlipList", "4C 8D 05 ? ? ? ? 0F B7 C1", 3, 7, kMulti},
    };

    // Entity and pool layout. Names follow the game's own: CEntity, CPed,
    // CVehicle, CReplayInterface, CViewport.
    namespace ped
    {
        constexpr uintptr_t kHealth = 0x280;        // float, current
        constexpr uintptr_t kMaxHealth = 0x284;     // float
        constexpr uintptr_t kArmor = 0x150C;        // float
        constexpr uintptr_t kGodMode = 0x189;       // byte, 1 = on
        constexpr uintptr_t kBoneList = 0x410;      // rage::fragInstNMGta*
        constexpr uintptr_t kPlayerInfo = 0x10A8;   // CPlayerInfo*
        constexpr uintptr_t kNetId = 0xE8;          // int32, player id
        constexpr uintptr_t kVehicle = 0xD10;       // CVehicle*, last used
        constexpr uintptr_t kPosition = 0x90;       // rage::Vec3
        constexpr uintptr_t kMatrix = 0x60;         // rage::spdMatrix44
        constexpr uintptr_t kEntityType = 0x1098;   // int32
        constexpr uintptr_t kConfigFlags = 0x1444;  // uint32
        constexpr uintptr_t kVisibleFlag = 0x145C;  // byte
        constexpr uintptr_t kWeaponManager = 0x10B8;// CWeaponManager*
        constexpr uintptr_t kRecoil = 0x2F4;        // float
        constexpr uintptr_t kSpread = 0x84;         // float
    }

    namespace vehicle
    {
        constexpr uintptr_t kEngineHealth = 0x8E8;  // float, 1000 full
        constexpr uintptr_t kBodyHealth = 0x878;    // float, 1000 full
        constexpr uintptr_t kPetrol = 0x790;        // float
        constexpr uintptr_t kDriver = 0xCA8;        // CPed*
        constexpr uintptr_t kHandling = 0x960;      // CHandlingData*
        constexpr uintptr_t kGravity = 0xC8C;       // float
        constexpr uintptr_t kDoorStatus = 0x13C0;   // uint32
        constexpr uintptr_t kWheels = 0xB78;        // CVehicleWheel**
        constexpr uintptr_t kWheelCount = 0xB90;    // uint32
    }

    namespace replay
    {
        constexpr uintptr_t kVehicleInterface = 0x10;
        constexpr uintptr_t kPedInterface = 0x18;
        constexpr uintptr_t kPickupInterface = 0x20;
        constexpr uintptr_t kObjectInterface = 0x28;

        constexpr uintptr_t kPedList = 0x100;       // CPed** , stride 0x10
        constexpr uintptr_t kPedMax = 0x108;        // int32
        constexpr uintptr_t kPedCount = 0x110;      // int32

        constexpr uintptr_t kVehicleList = 0x180;   // CVehicle**, stride 0x10
        constexpr uintptr_t kVehicleMax = 0x188;    // int32
        constexpr uintptr_t kVehicleCount = 0x190;  // int32
    }

    namespace viewport
    {
        constexpr uintptr_t kWidth = 0x9F0;         // int32
        constexpr uintptr_t kHeight = 0x9F4;        // int32
    }

    namespace world
    {
        constexpr uintptr_t kLocalPlayer = 0x08;    // CPed*
    }

    // Bone ids, for the ESP skeleton. Stable since 2015.
    enum Bone : int32_t
    {
        kHead = 0x0F9E,
        kNeck = 0x0999,
        kPelvis = 0x099C,
        kLeftFoot = 0x0E5C,
        kRightFoot = 0x0E6B,
    };

    // Sensitivity the aim math needs; not an offset, but it belongs beside one.
    constexpr float kDefaultMouseYaw = 0.022f;      // deg per mouse count, 800 dpi
    constexpr float kDefaultMousePitch = 0.022f;

    constexpr int kMaxPeds = 256;
    constexpr int kMaxVehicles = 300;
}
