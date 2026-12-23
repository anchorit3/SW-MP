#include "MpHooksInternal.h"
#include "CampaignHooks.h"
#include "EscapePodHooks.h"
#include "FleetTransfer.h"
#include "LobbyScreen.h"
#include "../core/Logger.h"
#include "../core/TextEncoding.h"
#include "../net/MpSession.h"

#include <MinHook.h>
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace swmp::hooks_detail {

FnFlightAddPilot        g_origFlightAddPilot        = nullptr;
FnFlightSetLeaderPilot  g_origFlightSetLeaderPilot  = nullptr;
FnFlightIsVisible       g_origFlightIsVisible       = nullptr;
FnContactBadgeUpdate    g_origContactBadgeUpdate    = nullptr;
FnContactsPanelAddBadge g_origContactsPanelAddBadge = nullptr;
FnContactsPanelTick     g_origContactsPanelTick     = nullptr;
FnFlightMemberSetRole   g_origFlightMemberSetRole   = nullptr;
FnWeaponToggle          g_origWeaponEnable          = nullptr;
FnWeaponToggle          g_origWeaponDisable         = nullptr;
ULONGLONG               g_lastContactsPanelSyncMs   = 0;
thread_local bool g_applyingRemoteFlight = false;
thread_local bool g_applyingRemoteStance = false;
uint32_t g_remoteFlightSeq = 0;

FnSetPause        g_origSetPause        = nullptr;
FnPushScreen      g_origPushScreen      = nullptr;
FnSetState        g_origSetState        = nullptr;
FnMainTick        g_origMainTick        = nullptr;
FnApplyDamage     g_origCarcassApplyDmg = nullptr;
FnApplyDamage     g_origShipApplyDmg    = nullptr;
FnPushCommand     g_origShipPushCmd     = nullptr;
FnSpawnShot       g_origSpawnShot       = nullptr;
FnMissileLaunch   g_origMissileLaunch   = nullptr;
FnCreateFloatMod  g_origCreateFloatMod  = nullptr;
FnComplexSpecBase g_origComplexSpecBase = nullptr;
FnSimpleSpecBase  g_origSimpleSpecBase  = nullptr;
FnShipAttachedRadarCollect g_origShipAttachedRadarCollect = nullptr;
FnPopScreen                g_origPopScreen                = nullptr;
FnResolveVoicePath         g_origResolveVoicePath         = nullptr;
FnBaseWindow2Init          g_origBaseWindow2Init          = nullptr;
FnSetCurrentTradeStation   g_origSetCurrentTradeStation   = nullptr;
FnGetCurrentState          g_origGetCurrentState          = nullptr;
FnHangarLaunchShip         g_origHangarLaunchShip         = nullptr;
FnHangarPlaceShip          g_origHangarPlaceShip          = nullptr;

bool g_installed = false;
void* g_worldMgr = nullptr;
void* g_projMgr = nullptr;
void* g_uiScreenStack = nullptr;
void* g_activeBaseWindow2 = nullptr;
void* g_registeredLuaState = nullptr;
std::unordered_map<uint32_t, uint32_t> g_hostLocalIdToNetId;
std::unordered_map<void*, std::string> g_lootNameByPtr;
std::unordered_map<std::string, uint32_t> g_localPilotToNetId;
std::vector<StationStockItem> g_preTradeStationStock;
std::atomic<int32_t> g_currentPauseMode{-1};
std::atomic<bool> g_emptyArenaMapLoaded{false};
std::atomic<bool> g_matchEndDialogShown{false};
std::atomic<bool> g_returnToLobbyRequested{false};
std::atomic<ULONGLONG> g_arenaLoadStartedMs{0};
std::atomic<bool> g_coopRadarSharingActive{false};
std::atomic<bool> g_coopRadarScanLogged{false};
std::atomic<bool> g_baseHangarOpen{false};
std::atomic<bool> g_dockedAtShopStation{false};
std::atomic<bool> g_dockPromptActive{false};
std::atomic<bool> g_dockPromptSuppressedUntilExit{false};
std::atomic<int>  g_pendingDockAction{0};
ULONGLONG g_lastDockCheckMs = 0;
bool g_lobbyMenuLocPatched = false;
bool g_origPauseLocCached = false;
bool g_pauseLocAttributed = false;
std::string g_origPauseLoc[3];
bool g_autoBootEnabled = true;
bool g_introSkipped = false;
bool g_pendingAutoLoadArena = false;
bool g_autoArenaTriggered = false;
int  g_autoLoadWaitTicks = 0;
thread_local bool g_applyingRemotePause = false;
thread_local bool g_applyingRemoteOrder = false;
thread_local bool g_applyingRemoteDeath   = false;
thread_local bool g_applyingRemoteShot    = false;
thread_local bool g_applyingRemoteDock    = false;
thread_local bool g_applyingRemoteLoot    = false;
thread_local bool g_applyingRemoteSpecial = false;

bool g_bgPatchedPeek    = false;
bool g_bgPatchedTick    = false;
bool g_mouseCoopPatched = false;

bool ApplyNop2Patch(uintptr_t checkAddr, const uint8_t expected[9], uintptr_t nopAddr) {
    auto* chkPtr = reinterpret_cast<const uint8_t*>(checkAddr);
    if (std::memcmp(chkPtr, expected, 9) != 0) {
        MP_LOG_ERROR("Background patch signature mismatch @ 0x%08X", static_cast<uint32_t>(checkAddr));
        return false;
    }
    auto* patchPtr = reinterpret_cast<uint8_t*>(nopAddr);
    DWORD oldProt = 0;
    if (!VirtualProtect(patchPtr, 2, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    patchPtr[0] = 0x90;
    patchPtr[1] = 0x90;
    VirtualProtect(patchPtr, 2, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), patchPtr, 2);
    return true;
}

void RestoreJz2Patch(uintptr_t nopAddr, uint8_t relByte) {
    auto* patchPtr = reinterpret_cast<uint8_t*>(nopAddr);
    DWORD oldProt = 0;
    if (VirtualProtect(patchPtr, 2, PAGE_EXECUTE_READWRITE, &oldProt)) {
        patchPtr[0] = 0x74;
        patchPtr[1] = relByte;
        VirtualProtect(patchPtr, 2, oldProt, &oldProt);
        FlushInstructionCache(GetCurrentProcess(), patchPtr, 2);
    }
}

bool ApplyMouseCoopNonExclusivePatch() {
    static constexpr uint8_t kExpectedLoad[6] = { 0x8B, 0x3D, 0xC8, 0x55, 0x64, 0x00 };
    if (std::memcmp(reinterpret_cast<const uint8_t*>(kAddrMouseCoopLoadInstr), kExpectedLoad, 6) != 0) {
        return false;
    }
    auto* constPtr = reinterpret_cast<uint32_t*>(kAddrDisclExclusiveConst);
    if (*constPtr != 1u) {
        return false;
    }
    DWORD oldProt = 0;
    if (!VirtualProtect(constPtr, sizeof(uint32_t), PAGE_READWRITE, &oldProt)) {
        return false;
    }
    *constPtr = 2u; // DISCL_EXCLUSIVE -> DISCL_NONEXCLUSIVE
    VirtualProtect(constPtr, sizeof(uint32_t), oldProt, &oldProt);
    return true;
}

void RestoreMouseCoopPatch() {
    auto* constPtr = reinterpret_cast<uint32_t*>(kAddrDisclExclusiveConst);
    DWORD oldProt = 0;
    if (VirtualProtect(constPtr, sizeof(uint32_t), PAGE_READWRITE, &oldProt)) {
        *constPtr = 1u;
        VirtualProtect(constPtr, sizeof(uint32_t), oldProt, &oldProt);
    }
}

bool VerifyStarWolves1PE() {
    HMODULE exeMod = GetModuleHandleA(nullptr);
    if (!exeMod) return false;

    const auto* base = reinterpret_cast<const uint8_t*>(exeMod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const uintptr_t imgBase = reinterpret_cast<uintptr_t>(exeMod);
    const DWORD ts = nt->FileHeader.TimeDateStamp;
    const DWORD sz = nt->OptionalHeader.SizeOfImage;

    MP_LOG_INFO("Host PE: Base=0x%08X TS=0x%08X Size=0x%08X",
                static_cast<uint32_t>(imgBase), ts, sz);

    if (imgBase == kExpectedImgBase && ts == kSw1TimeStamp && sz == kSw1SizeOfImage) {
        return true;
    }

    MP_LOG_ERROR("Unsupported executable for StarWolvesMP (expected StarWolves.exe TS=0x%08X)", kSw1TimeStamp);
    return false;
}

void* ResolveWorldManager() {
    if (g_worldMgr) {
        return g_worldMgr;
    }
    __try {
        const auto rootPtr = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!rootPtr) return nullptr;
        void* wm = *reinterpret_cast<void* const*>(rootPtr + 0x00);
        if (wm) {
            g_worldMgr = wm;
        }
        return wm;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int RunLuaStringSEH(const char* luaCode) {
    __try {
        void* L = *reinterpret_cast<void* const*>(kAddrLuaState);
        if (!L || !luaCode) return -1;
        auto fnDoStr = reinterpret_cast<FnLuaDoString>(kAddrLuaDoString);
        return fnDoStr(L, luaCode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

int32_t __fastcall Hook_GetCurrentState(void* ecx, void*) {
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) &&
        g_dockedAtShopStation.load(std::memory_order_acquire)) {
        const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
        // Unlock Mothership mount/unmount, slot editing, and keep "Stocznia" tab active
        // across Info / Buy / Sell popups (0x00527B87 = BaseWindow2::OnActivate) while docked at Bastion-7.
        if (retAddr == 0x00508944u ||
            retAddr == 0x00513B5Au ||
            retAddr == 0x00518EF6u ||
            retAddr == 0x00519334u ||
            retAddr == 0x00527B87u ||
            retAddr == 0x005281E8u) {
            return 6; // StateInterMission (!= 5)
        }
    }
    return g_origGetCurrentState(ecx);
}

int __fastcall Hook_SetState(void* ecx, void*, int32_t state) {
    if (ecx && !g_worldMgr) {
        g_worldMgr = reinterpret_cast<uint8_t*>(ecx) - 0x11C;
    }
    if (state == kStateLoadLevel) {
        MpHooks::ResetDockingStationState();
        g_registeredLuaState = nullptr;
    }
    if (g_matchEndDialogShown.load(std::memory_order_acquire) &&
        MpSession::IsHeadlessMatchEnded() &&
        state != kStateLoadLevel) {
        MP_LOG_INFO("[MATCH] Mission exit triggered (state=%d) — returning to MP Launcher", state);
        MpSession::FlushHeadlessResult();
        Logger::Shutdown();
        ExitProcess(0);
    }
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) &&
        g_autoArenaTriggered &&
        state == kStateMainMenu &&
        MpSession::IsHeadlessMatch()) {
        MP_LOG_INFO("[MATCH] Quit to Lobby triggered — returning to MP Launcher");
        MpSession::FlushHeadlessResult();
        Logger::Shutdown();
        ExitProcess(0);
    }
    if (state == kStateIntroVideos && g_autoBootEnabled && !g_introSkipped) {
        g_introSkipped = true;
        MP_LOG_INFO("[BOOT] Skipping intro videos -> MainMenu");
        state = kStateMainMenu;
    }
    if (state == kStateMainMenu) {
        lobby::CloseMissionChatIfOpen();
        g_baseHangarOpen.store(false, std::memory_order_release);
        g_dockedAtShopStation.store(false, std::memory_order_release);
        g_dockPromptActive.store(false, std::memory_order_release);
        g_dockPromptSuppressedUntilExit.store(false, std::memory_order_release);
        g_activeBaseWindow2 = nullptr;
        g_matchEndDialogShown.store(false, std::memory_order_release);
        g_pendingDockAction.store(0, std::memory_order_release);
        MpHooks::RestorePauseHudLabels();
    }
    if (state == kStateMainMenu && !g_autoBootEnabled &&
        (g_emptyArenaMapLoaded.load(std::memory_order_acquire) || CampaignHooks::IsInContractLevel())) {
        if (CampaignHooks::IsContractActive() && MpSession::IsConnectedAtomic() &&
            MpSession::IsHostSyncActive()) {
            CampaignHooks::RequestRetreat();
        }
        CampaignHooks::OnReturnedToMainMenu();
        MpSession::LeaveMatch();
        lobby::ReopenAfterMatch();
    } else if (state == kStateMainMenu && CampaignHooks::IsInContractLevel()) {
        CampaignHooks::OnReturnedToMainMenu();
    }
    if (state == kStateMainMenu || state == kStateLoadLevel) {
        MpHooks::CleanupStaleLevelEffects();
    }
    const int ret = g_origSetState(ecx, state);
    if (state == kStateMainMenu && !g_autoBootEnabled) {
        g_emptyArenaMapLoaded.store(false, std::memory_order_release);
        g_pendingAutoLoadArena = false;
    }
    if (state == kStateMainMenu && g_autoBootEnabled && !g_autoArenaTriggered &&
        !MpSession::IsHeadlessMatchEnded()) {
        g_pendingAutoLoadArena = true;
        g_autoLoadWaitTicks = 0;
    }
    return ret;
}

int __fastcall Hook_MainTick(void* ecx, void*) {
    FleetTransfer::TickSpike1Hotkeys();
    EscapePodHooks::Tick();
    CampaignHooks::Tick();
    lobby::Tick();
    const bool matchAborted = MpSession::ConsumeMatchAborted();
    const bool matchClosed = g_returnToLobbyRequested.exchange(false, std::memory_order_acq_rel);
    const bool inMatchLevel = g_emptyArenaMapLoaded.load(std::memory_order_acquire) ||
                              CampaignHooks::IsInContractLevel();
    if ((matchAborted || matchClosed) && !g_autoBootEnabled && inMatchLevel) {
        lobby::CloseMissionChatIfOpen();
        if (void* worldManager = ResolveWorldManager()) {
            Hook_SetState(static_cast<uint8_t*>(worldManager) + 0x11C, nullptr, kStateMainMenu);
        }
    }
    if (g_pendingAutoLoadArena) {
        if (++g_autoLoadWaitTicks >= 3) {
            g_pendingAutoLoadArena = false;
            g_autoArenaTriggered = true;
            MpHooks::LoadEmptyArenaLevel();
        }
    }
    if (!g_emptyArenaMapLoaded.load(std::memory_order_acquire) && CampaignHooks::IsInContractLevel()) {
        EnsureDockLuaCallbacksRegisteredSEH();
        EnsureLobbyMenuLocPatched();
    }
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        EnforceArenaNoCampaignUiFlagSEH();
        EnsureDockLuaCallbacksRegisteredSEH();
        EnsureLobbyMenuLocPatched();

        const int dockAct = g_pendingDockAction.exchange(0, std::memory_order_acq_rel);
        if (dockAct == 1) {
            g_dockPromptActive.store(false, std::memory_order_release);
            g_dockPromptSuppressedUntilExit.store(true, std::memory_order_release);
            if (g_uiScreenStack && g_origPushScreen &&
                FindCarcassByExactNameSEH("MP_SHOP_STATION") != nullptr &&
                !g_baseHangarOpen.load(std::memory_order_acquire)) {
                g_dockedAtShopStation.store(true, std::memory_order_release);
                g_baseHangarOpen.store(true, std::memory_order_release);
                MpHooks::SnapshotStationStock();
                g_origPushScreen(g_uiScreenStack, kScreenIdBaseHangar, 0);
                if (g_activeBaseWindow2) {
                    SwitchBaseWindowTabSEH(g_activeBaseWindow2, 2);
                }
            }
        } else if (dockAct == 2) {
            g_dockPromptActive.store(false, std::memory_order_release);
            g_dockPromptSuppressedUntilExit.store(true, std::memory_order_release);
        }

        const ULONGLONG nowMs = GetTickCount64();
        if (nowMs - g_lastDockCheckMs >= 250u) {
            g_lastDockCheckMs = nowMs;
            if (MpSession::IsArenaModeActive() &&
                !g_matchEndDialogShown.load(std::memory_order_acquire) &&
                !g_baseHangarOpen.load(std::memory_order_acquire) &&
                !g_dockPromptActive.load(std::memory_order_acquire)) {
                const uint32_t myBaseId = MpSession::IsHostSyncActive()
                    ? 1001u
                    : (MpSession::IsClientSyncActive() ? 2001u : 0u);
                if (myBaseId != 0u && FindCarcassByExactNameSEH("MP_SHOP_STATION") != nullptr) {
                    void* myBase = FindCarcassByNetIdNoBodyCheckSEH(myBaseId);
                    if (myBase && !ReadIsDeadSEH(myBase)) {
                        float pos[3] = {};
                        float quat[4] = {};
                        if (TryReadShipTransformSEH(myBase, pos, quat)) {
                            const float dx = pos[0] - kTradeStationPos[0];
                            const float dy = pos[1] - kTradeStationPos[1];
                            const float dz = pos[2] - kTradeStationPos[2];
                            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                            if (dist >= kTradeDockResetRadius) {
                                g_dockPromptSuppressedUntilExit.store(false, std::memory_order_release);
                            } else if (dist <= kTradeDockTriggerRadius &&
                                       !g_dockPromptSuppressedUntilExit.load(std::memory_order_acquire)) {
                                g_dockPromptActive.store(true, std::memory_order_release);
                                g_dockPromptSuppressedUntilExit.store(true, std::memory_order_release);
                                static constexpr const char* kDockPromptLuaUtf8 =
                                    "if ShowMsgBox and MP_OnDockShopYes and MP_OnDockShopNo then\n"
                                    "  ShowMsgBox(\"STACJA HANDLOWA BASTION-7\", "
                                    "\"Statek-Baza zbliżył się do Stacji Handlowej Bastion-7.|"
                                    "Czy chcesz zadokować i otworzyć sklep stacji?\", "
                                    "MP_OnDockShopYes, MP_OnDockShopNo)\n"
                                    "end\n";
                                const std::string luaCp1250 = Utf8ToCp1250(kDockPromptLuaUtf8);
                                if (RunLuaStringSEH(luaCp1250.c_str()) != 0) {
                                    g_dockPromptActive.store(false, std::memory_order_release);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    MpSession::TickOnGameThread();
    return g_origMainTick(ecx);
}

static uint32_t CleanupLivePortalGlowsSEH() {
    uint32_t marked = 0;
    __try {
        void* root = *reinterpret_cast<void* const*>(kAddrGlobalRoot);
        if (!root) return 0;
        void* sceneMgr = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(root) + 0x18);
        if (!sceneMgr) return 0;
        void* bucket = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(sceneMgr) + kPortalGlowBucketOffset);
        if (!bucket) return 0;
        void* node = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(bucket) + 0x08);
        for (uint32_t guard = 0; node && guard < 1024u; ++guard) {
            void* entity = *reinterpret_cast<void* const*>(node);
            if (entity && *reinterpret_cast<const uint32_t*>(entity) == kVtblPortalGlow) {
                *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(entity) + 0x10) = 1u;
                ++marked;
            }
            node = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(node) + 0x08);
        }
        if (marked > 0u) {
            using FnBucketDeleteMarked = void(__thiscall*)(void*);
            reinterpret_cast<FnBucketDeleteMarked>(kAddrBucketDeleteMarked)(bucket);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return marked;
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

bool MpHooks::Install() {
    if (g_installed) return true;
    if (!VerifyStarWolves1PE()) return false;

    char autoBootBuf[16] = {};
    if (GetEnvironmentVariableA("SW_MP_AUTOBOOT", autoBootBuf, sizeof(autoBootBuf)) > 0 &&
        std::strcmp(autoBootBuf, "0") == 0) {
        g_autoBootEnabled = false;
    } else {
        g_autoBootEnabled = true;
    }

    if (g_autoBootEnabled) {
        EnsureEmptyArenaLevelFiles();
    }

    const MH_STATUS initSt = MH_Initialize();
    if (initSt != MH_OK && initSt != MH_ERROR_ALREADY_INITIALIZED) {
        MP_LOG_ERROR("MH_Initialize failed (%d)", static_cast<int>(initSt));
        return false;
    }

    auto hookFn = [](uintptr_t addr, void* detour, void** orig, const char* name) -> bool {
        const MH_STATUS s1 = MH_CreateHook(reinterpret_cast<void*>(addr), detour, orig);
        if (s1 != MH_OK) {
            MP_LOG_ERROR("MH_CreateHook(%s @ 0x%08X) failed (%d)", name, static_cast<uint32_t>(addr), static_cast<int>(s1));
            return false;
        }
        MP_LOG_INFO("Prepared hook %s @ 0x%08X", name, static_cast<uint32_t>(addr));
        return true;
    };

    bool ok = true;
    ok &= hookFn(kAddrSetPause,        reinterpret_cast<void*>(&Hook_SetPause),           reinterpret_cast<void**>(&g_origSetPause),        "WorldManager::SetPause");
    ok &= hookFn(kAddrPushScreen,      reinterpret_cast<void*>(&Hook_PushScreen),         reinterpret_cast<void**>(&g_origPushScreen),      "UIScreenStack::PushScreen");
    ok &= hookFn(kAddrSetState,        reinterpret_cast<void*>(&Hook_SetState),           reinterpret_cast<void**>(&g_origSetState),        "GameStateMachine::SetState");
    ok &= lobby::CreateHooks();
    ok &= hookFn(kAddrMainTick,        reinterpret_cast<void*>(&Hook_MainTick),           reinterpret_cast<void**>(&g_origMainTick),        "GameApp::MainTick");
    ok &= hookFn(kAddrCarcassApplyDmg, reinterpret_cast<void*>(&Hook_CarcassApplyDamage), reinterpret_cast<void**>(&g_origCarcassApplyDmg), "Carcass::ApplyDamage");
    ok &= hookFn(kAddrShipApplyDmg,    reinterpret_cast<void*>(&Hook_ShipApplyDamage),    reinterpret_cast<void**>(&g_origShipApplyDmg),    "Ship::ApplyDamage");
    ok &= hookFn(kAddrShipPushCmd,     reinterpret_cast<void*>(&Hook_ShipPushCommand),    reinterpret_cast<void**>(&g_origShipPushCmd),     "Ship::PushCommand");
    ok &= hookFn(kAddrSpawnShot,       reinterpret_cast<void*>(&Hook_SpawnShot),           reinterpret_cast<void**>(&g_origSpawnShot),       "ProjectileManager::SpawnShot");
    ok &= hookFn(kAddrMissileLaunch,       reinterpret_cast<void*>(&Hook_MissileLaunch),           reinterpret_cast<void**>(&g_origMissileLaunch),   "MissileLaunch");
    ok &= hookFn(kAddrCreateFloatMod,      reinterpret_cast<void*>(&Hook_CreateFloatingModule),      reinterpret_cast<void**>(&g_origCreateFloatMod),  "ModuleFactory::CreateFloatingModule");
    ok &= hookFn(kAddrComplexSpecExecBase, reinterpret_cast<void*>(&Hook_ComplexSpecialExecuteBase), reinterpret_cast<void**>(&g_origComplexSpecBase), "ComplexSpecialAction::ExecuteBase");
    ok &= hookFn(kAddrSimpleSpecExecBase,  reinterpret_cast<void*>(&Hook_SimpleSpecialExecuteBase),  reinterpret_cast<void**>(&g_origSimpleSpecBase),  "SimpleSpecialAction::ExecuteBase");
    ok &= hookFn(kAddrShipAttachedRadarCollect, reinterpret_cast<void*>(&Hook_ShipAttachedRadarCollect), reinterpret_cast<void**>(&g_origShipAttachedRadarCollect), "ShipAttachedRadar::CollectVisible");
    ok &= hookFn(kAddrPopScreen,                reinterpret_cast<void*>(&Hook_PopScreen),                reinterpret_cast<void**>(&g_origPopScreen),                "UIScreenStack::PopScreen");
    ok &= hookFn(kAddrBaseWindow2Init,          reinterpret_cast<void*>(&Hook_BaseWindow2Init),          reinterpret_cast<void**>(&g_origBaseWindow2Init),          "BaseWindow2::Init");
    ok &= hookFn(kAddrSetCurrentTradeStation,   reinterpret_cast<void*>(&Hook_SetCurrentTradeStation),   reinterpret_cast<void**>(&g_origSetCurrentTradeStation),   "PlayerTeam::SetCurrentTradeStation");
    ok &= hookFn(kAddrGetCurrentState,          reinterpret_cast<void*>(&Hook_GetCurrentState),          reinterpret_cast<void**>(&g_origGetCurrentState),          "GameStateMachine::GetCurrentState");
    ok &= hookFn(kAddrHangarLaunchShip,         reinterpret_cast<void*>(&Hook_HangarLaunchShip),         reinterpret_cast<void**>(&g_origHangarLaunchShip),         "BigShipHangar::LaunchShip");
    ok &= hookFn(kAddrHangarPlaceShip,          reinterpret_cast<void*>(&Hook_HangarPlaceShip),          reinterpret_cast<void**>(&g_origHangarPlaceShip),          "BigShipHangar::PlaceShipToHangar");
    ok &= hookFn(kAddrResolveVoicePath,         reinterpret_cast<void*>(&Hook_ResolveVoicePath),         reinterpret_cast<void**>(&g_origResolveVoicePath),         "Sound::ResolveVoicePath");
    ok &= hookFn(kAddrFlightAddPilot,            reinterpret_cast<void*>(&Hook_FlightAddPilot),            reinterpret_cast<void**>(&g_origFlightAddPilot),            "Flight::AddPilot");
    ok &= hookFn(kAddrFlightSetLeaderPilot,      reinterpret_cast<void*>(&Hook_FlightSetLeaderPilot),      reinterpret_cast<void**>(&g_origFlightSetLeaderPilot),      "Flight::SetLeaderPilot");
    ok &= hookFn(kAddrFlightIsVisible,           reinterpret_cast<void*>(&Hook_FlightIsVisible),           reinterpret_cast<void**>(&g_origFlightIsVisible),           "Flight::IsVisible");
    ok &= hookFn(kAddrContactBadgeUpdate,        reinterpret_cast<void*>(&Hook_ContactBadgeUpdate),        reinterpret_cast<void**>(&g_origContactBadgeUpdate),        "ContactFlightBadge::Update");
    ok &= hookFn(kAddrContactsPanelAddBadge,     reinterpret_cast<void*>(&Hook_ContactsPanelAddBadge),     reinterpret_cast<void**>(&g_origContactsPanelAddBadge),     "ContactsPanel::AddFlightBadge");
    ok &= hookFn(kAddrContactsPanelTick,         reinterpret_cast<void*>(&Hook_ContactsPanelTick),         reinterpret_cast<void**>(&g_origContactsPanelTick),         "ContactsPanel::Tick");
    ok &= hookFn(kAddrFlightMemberSetRole,       reinterpret_cast<void*>(&Hook_FlightMemberSetRole),       reinterpret_cast<void**>(&g_origFlightMemberSetRole),       "FlightMember::SetRole");
    ok &= hookFn(kAddrWeaponEnable,              reinterpret_cast<void*>(&Hook_WeaponEnable),              reinterpret_cast<void**>(&g_origWeaponEnable),              "WeaponModule::Enable");
    ok &= hookFn(kAddrWeaponDisable,             reinterpret_cast<void*>(&Hook_WeaponDisable),             reinterpret_cast<void**>(&g_origWeaponDisable),             "WeaponModule::Disable");

    const MH_STATUS enAll = MH_EnableHook(MH_ALL_HOOKS);
    if (enAll != MH_OK) {
        MP_LOG_ERROR("MH_EnableHook(MH_ALL_HOOKS) failed (%d)", static_cast<int>(enAll));
        ok = false;
    } else {
        MP_LOG_INFO("All engine hooks enabled cleanly (batched)");
    }
    ok &= EscapePodHooks::Install();
    ok &= CampaignHooks::Install();

    static constexpr uint8_t kExpectedPeek[9] = { 0xA1, 0x68, 0x45, 0x6D, 0x00, 0x85, 0xC0, 0x74, 0x11 };
    static constexpr uint8_t kExpectedTick[9] = { 0xA1, 0x68, 0x45, 0x6D, 0x00, 0x85, 0xC0, 0x74, 0x40 };
    g_bgPatchedPeek = ApplyNop2Patch(kAddrPeekMsgBranch,  kExpectedPeek, kAddrPeekMsgBranch + 7);
    g_bgPatchedTick = ApplyNop2Patch(kAddrMainTickBranch, kExpectedTick, kAddrMainTickBranch + 7);
    if (g_bgPatchedPeek && g_bgPatchedTick) {
        MP_LOG_INFO("Enabled background simulation patch (0x00492817 & 0x0049285E)");
    }

    g_mouseCoopPatched = ApplyMouseCoopNonExclusivePatch();
    if (g_mouseCoopPatched) {
        MP_LOG_INFO("Patched mouse DirectInput coop constant (0x006455C8: DISCL_EXCLUSIVE -> DISCL_NONEXCLUSIVE)");
    }

    g_installed = ok;
    return ok;
}

void MpHooks::Uninstall() {
    if (!g_installed) return;
    if (g_mouseCoopPatched) {
        RestoreMouseCoopPatch();
        g_mouseCoopPatched = false;
    }
    if (g_bgPatchedPeek) {
        RestoreJz2Patch(kAddrPeekMsgBranch + 7, 0x11);
        g_bgPatchedPeek = false;
    }
    if (g_bgPatchedTick) {
        RestoreJz2Patch(kAddrMainTickBranch + 7, 0x40);
        g_bgPatchedTick = false;
    }
    g_coopRadarSharingActive.store(false);
    g_coopRadarScanLogged.store(false);
    MpHooks::ResetDockingStationState();
    g_registeredLuaState = nullptr;
    g_lobbyMenuLocPatched = false;
    MH_DisableHook(reinterpret_cast<void*>(kAddrWeaponDisable));
    MH_DisableHook(reinterpret_cast<void*>(kAddrWeaponEnable));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightMemberSetRole));
    MH_DisableHook(reinterpret_cast<void*>(kAddrHangarPlaceShip));
    MH_DisableHook(reinterpret_cast<void*>(kAddrHangarLaunchShip));
    MH_DisableHook(reinterpret_cast<void*>(kAddrGetCurrentState));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSetCurrentTradeStation));
    MH_DisableHook(reinterpret_cast<void*>(kAddrBaseWindow2Init));
    MH_DisableHook(reinterpret_cast<void*>(kAddrPopScreen));
    MH_DisableHook(reinterpret_cast<void*>(kAddrShipAttachedRadarCollect));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSimpleSpecExecBase));
    MH_DisableHook(reinterpret_cast<void*>(kAddrComplexSpecExecBase));
    MH_DisableHook(reinterpret_cast<void*>(kAddrCreateFloatMod));
    MH_DisableHook(reinterpret_cast<void*>(kAddrMissileLaunch));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSpawnShot));
    MH_DisableHook(reinterpret_cast<void*>(kAddrShipPushCmd));
    MH_DisableHook(reinterpret_cast<void*>(kAddrShipApplyDmg));
    MH_DisableHook(reinterpret_cast<void*>(kAddrCarcassApplyDmg));
    lobby::RemoveHooks();
    MH_DisableHook(reinterpret_cast<void*>(kAddrSetState));
    MH_DisableHook(reinterpret_cast<void*>(kAddrPushScreen));
    MH_DisableHook(reinterpret_cast<void*>(kAddrSetPause));
    MH_DisableHook(reinterpret_cast<void*>(kAddrMainTick));
    g_lastContactsPanelSyncMs = 0;
    MH_DisableHook(reinterpret_cast<void*>(kAddrContactsPanelTick));
    MH_DisableHook(reinterpret_cast<void*>(kAddrContactsPanelAddBadge));
    MH_DisableHook(reinterpret_cast<void*>(kAddrContactBadgeUpdate));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightIsVisible));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightSetLeaderPilot));
    MH_DisableHook(reinterpret_cast<void*>(kAddrFlightAddPilot));
    g_installed = false;
    CampaignHooks::Shutdown();
    EscapePodHooks::Shutdown();
    MH_Uninitialize();
    g_worldMgr = nullptr;
    g_projMgr = nullptr;
    g_hostLocalIdToNetId.clear();
    g_lootNameByPtr.clear();
}

bool MpHooks::IsInstalled() {
    return g_installed;
}

uint32_t MpHooks::CleanupStaleLevelEffects() {
    const uint32_t count = CleanupLivePortalGlowsSEH();
    if (count > 0u) {
        MP_LOG_INFO("[CLEANUP] Destroyed %u active PortalGlow effect(s) before level transition", count);
    }
    return count;
}

bool MpHooks::RunLuaString(const char* luaCode) {
    const int rc = RunLuaStringSEH(luaCode);
    if (rc != 0) {
        MP_LOG_ERROR("RunLuaString failed (rc=%d)", rc);
        return false;
    }
    return true;
}

} // namespace swmp
