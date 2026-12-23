#pragma once
// Offsets1158.hpp - RVAs measured from GTA5_Enhanced.exe, build 1.73-1158.13.
//
// Source: live module image dumped from the running game at 2026-12-09 13:52,
// 0x05B45200 bytes, 0 unreadable pages. Every row below was confirmed twice:
// once by scanning the signature in that image, once by the value being present
// in a third-party pattern cache written against the same build. The two agree
// on all 57 rows, which is the reason to trust a number over a guess.
//
// These are raw match offsets, the same quantity PatternScanner stores in
// pattern_cache.bin. A feature that needs the global behind a match applies the
// same calculator the scanning path uses - see the chain block at the bottom.
//
// One build only. On a title update the signatures are still the source of
// truth; this table is a fallback and a cross-check, not a replacement.

#include <cstddef>
#include <cstdint>

namespace BnnyMenu::Offsets1158
{
    inline constexpr std::uint32_t kModuleSize = 0x05B45200;
    inline constexpr char kBuild[]           = "1.73 - 1158.13";

    // signature match offsets
    inline constexpr std::ptrdiff_t kBEData                                        = 0x000378FC; // BEData
    inline constexpr std::ptrdiff_t kBattlEyeStatusUpdatePatch                     = 0x000477D5; // BattlEyeStatusUpdatePatch
    inline constexpr std::ptrdiff_t kAnticheatInitializedHash_and_GetAnticheatInitializedHash = 0x0007B568; // AnticheatInitializedHash&GetAnticheatInitializedHash
    inline constexpr std::ptrdiff_t kGetAnticheatInitializedHash2                  = 0x0007C4D5; // GetAnticheatInitializedHash2
    inline constexpr std::ptrdiff_t kIDXGISwapChain                                = 0x000A6447; // IDXGISwapChain
    inline constexpr std::ptrdiff_t kNetworkSession                                = 0x000FBE94; // NetworkSession
    inline constexpr std::ptrdiff_t kVersion                                       = 0x0052DFE0; // Version
    inline constexpr std::ptrdiff_t kObjectPool                                    = 0x0055C231; // ObjectPool
    inline constexpr std::ptrdiff_t kScreenRes                                     = 0x006D2D6D; // ScreenRes
    inline constexpr std::ptrdiff_t kRegionCode                                    = 0x00727C3A; // RegionCode
    inline constexpr std::ptrdiff_t kScMembershipStuff                             = 0x00761DF3; // ScMembershipStuff
    inline constexpr std::ptrdiff_t kInitNativeTables                              = 0x0091BF4A; // InitNativeTables
    inline constexpr std::ptrdiff_t kScriptPrograms                                = 0x0091C096; // ScriptPrograms
    inline constexpr std::ptrdiff_t kScriptGlobals                                 = 0x0091DCD7; // ScriptGlobals
    inline constexpr std::ptrdiff_t kScriptVM                                      = 0x0091DD54; // ScriptVM
    inline constexpr std::ptrdiff_t kRunScriptThreads                              = 0x00920A4A; // RunScriptThreads
    inline constexpr std::ptrdiff_t kTriggerWeaponDamageEvent                      = 0x00DE9939; // TriggerWeaponDamageEvent
    inline constexpr std::ptrdiff_t kPedPool                                       = 0x00E0C3C0; // PedPool
    inline constexpr std::ptrdiff_t kVehiclePool                                   = 0x00F06E13; // VehiclePool
    inline constexpr std::ptrdiff_t kMigrateObject                                 = 0x0101E284; // MigrateObject
    inline constexpr std::ptrdiff_t kIsSessionStarted                              = 0x0102ED1F; // IsSessionStarted
    inline constexpr std::ptrdiff_t kPedFactory                                    = 0x010CDB7B; // PedFactory
    inline constexpr std::ptrdiff_t kReceiveNetMessage                             = 0x011B2B61; // ReceiveNetMessage
    inline constexpr std::ptrdiff_t kQueueDependency_and_SigScanMemory             = 0x0123BEDF; // QueueDependency&SigScanMemory
    inline constexpr std::ptrdiff_t kAnticheatContext                              = 0x0123C090; // AnticheatContext
    inline constexpr std::ptrdiff_t kGetSessionByGamerHandle                       = 0x01290E48; // GetSessionByGamerHandle
    inline constexpr std::ptrdiff_t kNetworkObjectMgr_and_GetSyncTreeForType       = 0x0137F4CA; // NetworkObjectMgr&GetSyncTreeForType
    inline constexpr std::ptrdiff_t kGetNetPlayerFromPID                           = 0x0139C062; // GetNetPlayerFromPID
    inline constexpr std::ptrdiff_t kScriptThreads                                 = 0x013CFAE6; // ScriptThreads
    inline constexpr std::ptrdiff_t kNetworkPlayerMgr                              = 0x01411D94; // NetworkPlayerMgr
    inline constexpr std::ptrdiff_t kQueuePacket                                   = 0x01411F2A; // QueuePacket
    inline constexpr std::ptrdiff_t kWriteNetArrayData                             = 0x01417D1E; // WriteNetArrayData
    inline constexpr std::ptrdiff_t kNetArrayCachedDataPatch                       = 0x01417F49; // NetArrayCachedDataPatch
    inline constexpr std::ptrdiff_t kSendEventAck                                  = 0x0141FFF4; // SendEventAck
    inline constexpr std::ptrdiff_t kNetEventMgr                                   = 0x014210E4; // NetEventMgr
    inline constexpr std::ptrdiff_t kAssignPhysicalIndex                           = 0x0143AA83; // AssignPhysicalIndex
    inline constexpr std::ptrdiff_t kShouldUseNodeCache_and_Nullsub                = 0x0143D1D5; // ShouldUseNodeCache&Nullsub
    inline constexpr std::ptrdiff_t kWriteSyncTree                                 = 0x0143D910; // WriteSyncTree
    inline constexpr std::ptrdiff_t kGetPoolType                                   = 0x01475FE3; // GetPoolType
    inline constexpr std::ptrdiff_t kJoinSessionByInfo                             = 0x0148898D; // JoinSessionByInfo
    inline constexpr std::ptrdiff_t kSetJoinRequestPoolTypePatch                   = 0x01498E62; // SetJoinRequestPoolTypePatch
    inline constexpr std::ptrdiff_t kHandleJoinRequestIgnorePoolPatch              = 0x014AA466; // HandleJoinRequestIgnorePoolPatch
    inline constexpr std::ptrdiff_t kGetPackedStatData                             = 0x014C677E; // GetPackedStatData
    inline constexpr std::ptrdiff_t kTransactionMgr                                = 0x014CB1D8; // TransactionMgr
    inline constexpr std::ptrdiff_t kGetActiveBasket                               = 0x014CBAB9; // GetActiveBasket
    inline constexpr std::ptrdiff_t kSpectatePatch                                 = 0x014F3D68; // SpectatePatch
    inline constexpr std::ptrdiff_t kIsNodeInScope                                 = 0x01556706; // IsNodeInScope
    inline constexpr std::ptrdiff_t kNetworkPlayerMgrShutdown                      = 0x0156DE4B; // NetworkPlayerMgrShutdown
    inline constexpr std::ptrdiff_t kNetCatalog_and_GetCatalogItem                 = 0x015BFA15; // NetCatalog&GetCatalogItem
    inline constexpr std::ptrdiff_t kGetNetObjectById                              = 0x01745E55; // GetNetObjectById
    inline constexpr std::ptrdiff_t kCStatsMgr                                     = 0x01C3CA3B; // CStatsMgr
    inline constexpr std::ptrdiff_t kModelSpawnBypass                              = 0x01CD7EB0; // ModelSpawnBypass
    inline constexpr std::ptrdiff_t kRequestControl                                = 0x01CD8E25; // RequestControl
    inline constexpr std::ptrdiff_t kWorldModelSpawnBypass                         = 0x01CF1181; // WorldModelSpawnBypass
    inline constexpr std::ptrdiff_t kWndProc                                       = 0x01F4363F; // WndProc
    inline constexpr std::ptrdiff_t kHandlesAndPtrs                                = 0x022650C8; // HandlesAndPtrs
    inline constexpr std::ptrdiff_t kBattlEyeServerProcessPlayerJoin               = 0x057FBF61; // BattlEyeServerProcessPlayerJoin

    // RIP-relative globals, resolved from the match and read in the same dump.
    // The value column is what the pointer held at dump time: live heap for the
    // factory and the script thread array, module-resident for the player manager.
    inline constexpr std::ptrdiff_t kPedFactoryGlobal    = 0x0434A958; // -> 0x15A386A0280
    inline constexpr std::ptrdiff_t kScriptThreadsGlobal = 0x03ED4BD8; // -> 0x15A3B690000
    inline constexpr std::ptrdiff_t kPlayerMgrGlobal     = 0x047669C8; // -> module + 0x9CB840

    // The six cache records that did not join by RVA. Named by set difference
    // against the menu's own cache-hit list, then pinned by the bytes at the
    // offset: each one is a function entry that carries a five-byte jmp, so the
    // pattern matches the *hooked* form rather than the untouched prologue.
    // That is why our signatures missed them: ours describe the original entry.
    inline constexpr std::ptrdiff_t kGameSkeletonUpdate     = 0x00156FE0; // E9 .. ; 48 8B 81 40 01 00 00 48 85 C0
    inline constexpr std::ptrdiff_t kHttpStartRequest       = 0x011BFDF0; // E9 .. ; 28 48 89 CE 8B 81 E4 18 00 00 FF C8 83 F8 04
    inline constexpr std::ptrdiff_t kWriteNodeData          = 0x015566A0; // E9 .. ; 00 00 48 8B 01 48 8B 40 10 48 FF E0
    inline constexpr std::ptrdiff_t kPrepareMetricForSending = 0x007040A0; // E9 .. ; 53 48 83 EC 30 4C 89 CB 4C 89 C6
    inline constexpr std::ptrdiff_t kHwndOrGtaPlusA         = 0x000AC013; // E8 .. ; 84 C0 74 17 89 F1 E8 ..
    inline constexpr std::ptrdiff_t kHwndOrGtaPlusB         = 0x00508265; // E8 .. ; 84 C0 74 25 48 8B 0D .. BA F0 FF FF FF
}
