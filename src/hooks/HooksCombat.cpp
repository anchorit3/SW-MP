#include "MpHooksInternal.h"
#include "EscapePodHooks.h"
#include "../core/Logger.h"
#include "../net/MpSession.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace swmp::hooks_detail {

bool TryFindMountedModuleSlotIndexSEH(void* ship, void* targetMod, uint8_t& outSlotIndex) {
    __try {
        if (!ship || !targetMod) return false;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        void* holdersList = bytes + 0xDE8;
        uint32_t idx = 0;
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            void* slotsList = hBytes + 0x3C;
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                if (mod == targetMod) {
                    outSlotIndex = static_cast<uint8_t>(idx);
                    return true;
                }
                ++idx;
                if (idx >= 64u) return false;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindMountedModuleBySlotIndexSEH(void* ship, uint8_t slotIndex) {
    __try {
        if (!ship || slotIndex >= 64u) return nullptr;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        void* holdersList = bytes + 0xDE8;
        uint32_t idx = 0;
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            void* slotsList = hBytes + 0x3C;
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                if (idx == slotIndex) {
                    return mod;
                }
                ++idx;
                if (idx >= 64u) return nullptr;
            }
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool TryReadWeaponEnabledFlagSEH(void* mod, uint32_t& outEnabled) {
    __try {
        if (!mod) return false;
        outEnabled = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(mod) + 0x9EC);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsWeaponToggleModuleSEH(void* mod) {
    __try {
        if (!mod) return false;
        const uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(mod);
        return vtbl != 0 && *reinterpret_cast<const uintptr_t*>(vtbl + 0x70) == kAddrWeaponEnable;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* TryGetModuleOwnerShipSEH(void* mod) {
    __try {
        if (!mod) return nullptr;
        auto fnOwner = reinterpret_cast<FnModuleGetOwnerShip>(kAddrModuleGetOwnerShip);
        return fnOwner(mod);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool ApplyRemoteWeaponToggleSEH(void* ship, uint8_t slotIndex, bool enabled) {
    __try {
        if (!ship || !g_origWeaponEnable || !g_origWeaponDisable) return false;
        if (!IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        void* mod = FindMountedModuleBySlotIndexSEH(ship, slotIndex);
        if (!mod || !IsWeaponToggleModuleSEH(mod)) return false;
        if (enabled) {
            g_origWeaponEnable(mod);
        } else {
            g_origWeaponDisable(mod);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void HandleWeaponToggleHook(void* mod, bool enable) {
    uint32_t prevEnabled = 0u;
    const bool hadPrev = TryReadWeaponEnabledFlagSEH(mod, prevEnabled);
    if (enable) {
        g_origWeaponEnable(mod);
    } else {
        g_origWeaponDisable(mod);
    }
    if (g_applyingRemoteStance || !hadPrev || prevEnabled == (enable ? 1u : 0u)) {
        return;
    }
    const bool isClient = MpSession::IsClientSyncActive();
    const bool isHost = MpSession::IsHostSyncActive();
    if (!isClient && !isHost) {
        return;
    }
    void* ownerShip = TryGetModuleOwnerShipSEH(mod);
    if (!ownerShip) {
        return;
    }
    const bool arenaMode = MpSession::IsArenaModeActive();
    uint32_t shipId = 0u;
    if (!TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(ownerShip), arenaMode, shipId)) {
        return;
    }
    const bool owned = isClient ? (!arenaMode || IsFleet2NetId(shipId)) : (!arenaMode || IsFleet1NetId(shipId));
    if (!owned) {
        return;
    }
    uint8_t slotIdx = 0u;
    if (!TryFindMountedModuleSlotIndexSEH(ownerShip, mod, slotIdx)) {
        return;
    }
    MpSession::OnLocalShipStanceChanged(StanceKind::WeaponToggle, shipId, slotIdx, enable ? 1 : 0);
}

void __fastcall Hook_WeaponEnable(void* ecx, void*) {
    HandleWeaponToggleHook(ecx, true);
}

void __fastcall Hook_WeaponDisable(void* ecx, void*) {
    HandleWeaponToggleHook(ecx, false);
}

float ApplyDamageWithSync(FnApplyDamage origFn, void* ecx, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    if (!g_applyingRemoteDeath && MpSession::ShouldSuppressClientDamage()) {
        return ReadCurHpSEH(ecx);
    }
    if (!g_applyingRemoteDeath && MpSession::IsHostSyncActive()) {
        const bool wasDead = ReadIsDeadSEH(ecx);
        uint32_t netId = 0;
        const bool hasId = TryReadCarcassNetIdNoBodyCheckSEH(
            reinterpret_cast<uintptr_t>(ecx), MpSession::IsArenaModeActive(), netId);
        const float retHp = origFn(ecx, dmg, a, b, c, d);
        if (hasId && !wasDead && (retHp <= 0.0f || ReadIsDeadSEH(ecx))) {
            MpSession::OnHostShipDestroyed(netId);
        }
        return retHp;
    }
    return origFn(ecx, dmg, a, b, c, d);
}

float __fastcall Hook_CarcassApplyDamage(void* ecx, void*, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    if (EscapePodHooks::ShouldBlockCarcassDamage(ecx, dmg)) {
        return ReadCurHpSEH(ecx);
    }
    return ApplyDamageWithSync(g_origCarcassApplyDmg, ecx, dmg, a, b, c, d);
}

float __fastcall Hook_ShipApplyDamage(void* ecx, void*, float dmg, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    return ApplyDamageWithSync(g_origShipApplyDmg, ecx, dmg, a, b, c, d);
}

void* ResolveProjectileManager() {
    if (g_projMgr) {
        return g_projMgr;
    }
    __try {
        auto fnGetApp = reinterpret_cast<FnGetGameApp>(kAddrGetGameApp);
        auto fnGetPm  = reinterpret_cast<FnGetProjMgr>(kAddrGetProjMgr);
        void* app = fnGetApp ? fnGetApp() : nullptr;
        void* pm  = (app && fnGetPm) ? fnGetPm(app) : nullptr;
        if (pm) {
            g_projMgr = pm;
        }
        return pm;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void CopyCstrSEH(const char* src, char* dst, size_t dstSize) {
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!src) return;
    __try {
        std::strncpy(dst, src, dstSize - 1);
        dst[dstSize - 1] = '\0';
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
    }
}

bool TryCaptureWeaponShotSEH(void* refPt, const float* dirVec3, MsgWeaponShot& outMsg) {
    __try {
        if (!refPt || !dirVec3) return false;
        auto fnGetPos = reinterpret_cast<FnRefPtGetPos>(kAddrRefPtGetPos);
        auto fnGetOri = reinterpret_cast<FnRefPtGetOri>(kAddrRefPtGetOri);
        fnGetPos(refPt, outMsg.pos);
        fnGetOri(refPt, outMsg.quat);
        outMsg.dir[0] = dirVec3[0];
        outMsg.dir[1] = dirVec3[1];
        outMsg.dir[2] = dirVec3[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryCaptureMissileLaunchSEH(const void* rocketDesc, void* ownerShip, void* targetShip,
                                const float* launchPos, const float* launchQuat,
                                float initSpeed, uint32_t extraParam, bool arenaMode,
                                MsgMissileLaunch& outMsg) {
    __try {
        if (!rocketDesc || !ownerShip || !launchPos || !launchQuat) return false;
        uint32_t ownerNetId = 0;
        if (!TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ownerShip), arenaMode, ownerNetId)) {
            return false;
        }
        uint32_t targetNetId = 0;
        if (targetShip) {
            TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(targetShip), arenaMode, targetNetId);
        }

        const auto* descBytes = reinterpret_cast<const uint8_t*>(rocketDesc);
        const char* rocketName   = *reinterpret_cast<const char* const*>(descBytes + 0x88);
        const char* guidanceName = *reinterpret_cast<const char* const*>(descBytes + 0x100);
        const char* warheadName  = *reinterpret_cast<const char* const*>(descBytes + 0x178);

        outMsg = {};
        outMsg.hdr = { MsgType::MissileLaunch, 0, kProtocolVersion };
        outMsg.ownerNetId  = ownerNetId;
        outMsg.targetNetId = targetNetId;
        outMsg.pos[0] = launchPos[0]; outMsg.pos[1] = launchPos[1]; outMsg.pos[2] = launchPos[2];
        outMsg.quat[0] = launchQuat[0]; outMsg.quat[1] = launchQuat[1]; outMsg.quat[2] = launchQuat[2]; outMsg.quat[3] = launchQuat[3];
        outMsg.initSpeed  = initSpeed;
        outMsg.extraParam = extraParam;
        CopyCstrSEH(rocketName,   outMsg.rocketName,   sizeof(outMsg.rocketName));
        CopyCstrSEH(guidanceName, outMsg.guidanceName, sizeof(outMsg.guidanceName));
        CopyCstrSEH(warheadName,  outMsg.warheadName,  sizeof(outMsg.warheadName));
        return outMsg.rocketName[0] && outMsg.guidanceName[0] && outMsg.warheadName[0];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReplayWeaponShotSEH(void* projMgr, EngineRefPoint* refPt, const MsgWeaponShot& msg, uint32_t localShooterEntId) {
    __try {
        if (!projMgr || !g_origSpawnShot || !refPt) return false;
        g_origSpawnShot(projMgr, refPt, msg.dir, msg.arg2, msg.arg3, msg.shotClass,
                        msg.visualIdx, msg.arg6, msg.damage, localShooterEntId);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReplayMissileLaunchSEH(const MsgMissileLaunch& msg, void* localOwnerShip, void* localTargetShip) {
    __try {
        if (!g_origMissileLaunch || !localOwnerShip) return false;
        alignas(8) uint8_t fakeRocketDesc[0x190] = {};
        *reinterpret_cast<const char**>(fakeRocketDesc + 0x88)  = msg.rocketName;
        *reinterpret_cast<const char**>(fakeRocketDesc + 0x100) = msg.guidanceName;
        *reinterpret_cast<const char**>(fakeRocketDesc + 0x178) = msg.warheadName;
        return g_origMissileLaunch(fakeRocketDesc, localOwnerShip, msg.pos, msg.quat,
                                   msg.initSpeed, localTargetShip, msg.extraParam) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall Hook_SpawnShot(void* ecx, void*, void* refPt, const float* dirVec3,
                              uint32_t arg2, uint32_t arg3, uint32_t shotClass,
                              uint32_t visualIdx, uint32_t arg6, float damage, uint32_t shooterEntId) {
    g_projMgr = ecx;
    if (!g_applyingRemoteShot && MpSession::IsClientSyncActive()) {
        return 1;
    }

    const int ret = g_origSpawnShot(ecx, refPt, dirVec3, arg2, arg3, shotClass, visualIdx, arg6, damage, shooterEntId);

    if (!g_applyingRemoteShot && MpSession::IsHostSyncActive()) {
        const bool arenaMode = MpSession::IsArenaModeActive();
        uint32_t shooterNetId = 0;
        auto it = g_hostLocalIdToNetId.find(shooterEntId);
        if (it != g_hostLocalIdToNetId.end()) {
            shooterNetId = it->second;
        } else if (!arenaMode) {
            shooterNetId = shooterEntId;
        }

        if (!arenaMode || shooterNetId != 0u) {
            MsgWeaponShot msg{};
            msg.hdr = { MsgType::WeaponShot, 0, kProtocolVersion };
            msg.shooterNetId = shooterNetId;
            msg.arg2 = arg2;
            msg.arg3 = arg3;
            msg.shotClass = shotClass;
            msg.visualIdx = visualIdx;
            msg.arg6 = arg6;
            msg.damage = damage;
            if (TryCaptureWeaponShotSEH(refPt, dirVec3, msg)) {
                MpSession::OnHostWeaponShot(msg);
            }
        }
    }
    return ret;
}

void* __cdecl Hook_MissileLaunch(const void* rocketDesc, void* ownerShip, const float* launchPos,
                                 const float* launchQuat, float initSpeed, void* targetShip, uint32_t extraParam) {
    if (!g_applyingRemoteShot && MpSession::IsClientSyncActive()) {
        return nullptr;
    }

    MsgMissileLaunch missileMsg{};
    bool shouldBroadcast = false;
    if (!g_applyingRemoteShot && MpSession::IsHostSyncActive()) {
        shouldBroadcast = TryCaptureMissileLaunchSEH(
            rocketDesc, ownerShip, targetShip, launchPos, launchQuat,
            initSpeed, extraParam, MpSession::IsArenaModeActive(), missileMsg);
    }

    void* missile = g_origMissileLaunch(rocketDesc, ownerShip, launchPos, launchQuat, initSpeed, targetShip, extraParam);
    if (missile != nullptr && shouldBroadcast) {
        MpSession::OnHostMissileLaunch(missileMsg);
    }
    return missile;
}

void* __fastcall Hook_CreateFloatingModule(void* modFactory, void*, const char* modName) {
    if (!g_applyingRemoteLoot && !EscapePodHooks::IsSpawningClientProxy() && MpSession::IsClientSyncActive()) {
        return nullptr; // Client only spawns loot containers synced from Host
    }
    void* container = g_origCreateFloatMod(modFactory, modName);
    if (container && modName && modName[0]) {
        g_lootNameByPtr[container] = modName;
    }
    return container;
}

bool TryReadSpecialMetaSEH(void* thisSpecial, bool arenaOnly, uint32_t& outCasterNetId, uint32_t& outActionType) {
    __try {
        if (!thisSpecial) return false;
        void* pilot = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(thisSpecial) + 0xE4);
        if (!pilot) return false;
        auto fnPilotGetShip = reinterpret_cast<FnPilotGetShip>(kAddrPilotGetShip);
        void* casterShip = fnPilotGetShip ? fnPilotGetShip(pilot) : nullptr;
        if (!casterShip) return false;
        if (!TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(casterShip), arenaOnly, outCasterNetId)) {
            return false;
        }
        void** vtbl = *reinterpret_cast<void***>(thisSpecial);
        if (!vtbl || !vtbl[5]) return false;
        outActionType = reinterpret_cast<FnSpecGetTypeId>(vtbl[5])(thisSpecial);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindPilotSpecialActionSEH(void* casterShip, uint32_t actionType) {
    __try {
        if (!casterShip) return nullptr;
        auto fnShipGetPilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot);
        void* pilot = fnShipGetPilot ? fnShipGetPilot(casterShip) : nullptr;
        if (!pilot) return nullptr;

        auto fnBegin = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapBegin);
        auto fnEnd   = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapEnd);
        auto fnNeq   = reinterpret_cast<FnSpecMapNeq>(kAddrSpecMapNeq);
        auto fnNext  = reinterpret_cast<FnSpecMapNext>(kAddrSpecMapNext);
        auto fnVal   = reinterpret_cast<FnSpecMapVal>(kAddrSpecMapVal);
        void* specMap = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;

        void* it = nullptr;
        void* endIt = nullptr;
        fnBegin(specMap, &it);
        fnEnd(specMap, &endIt);

        uint32_t guard = 0;
        while (fnNeq(&it, &endIt) && guard < 64u) {
            void* spec = fnVal(&it);
            if (spec) {
                void** vtbl = *reinterpret_cast<void***>(spec);
                if (vtbl && vtbl[5] && reinterpret_cast<FnSpecGetTypeId>(vtbl[5])(spec) == actionType) {
                    return spec;
                }
            }
            fnNext(&it);
            ++guard;
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool CollectShipCombatHudStateSEH(void* ship, uint32_t shipId, MsgShipCombatHudSync& outMsg) {
    __try {
        if (!ship || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        std::memset(&outMsg, 0, sizeof(outMsg));
        outMsg.hdr = { MsgType::ShipCombatHudSync, 0, kProtocolVersion };
        outMsg.shipId = shipId;

        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        void* holdersList = bytes + 0xDE8;
        uint32_t idx = 0;
        for (int32_t hi = 0; hi < holderCount && idx < 64u; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            void* slotsList = hBytes + 0x3C;
            for (int32_t si = 0; si < slotCount && idx < 64u; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                if (IsWeaponToggleModuleSEH(mod) && outMsg.rocketCount < kMaxSyncedRocketSlots) {
                    const int32_t rawAmmo = *reinterpret_cast<const int32_t*>(
                        reinterpret_cast<const uint8_t*>(mod) + 0x7A0);
                    const int32_t clamped = std::clamp(rawAmmo, 0, 32767);
                    RocketAmmoEntry& e = outMsg.rockets[outMsg.rocketCount++];
                    e.slotIndex = static_cast<uint8_t>(idx);
                    e.reserved = 0u;
                    e.ammoCount = static_cast<int16_t>(clamped);
                }
                ++idx;
            }
        }

        auto fnShipGetPilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot);
        void* pilot = fnShipGetPilot ? fnShipGetPilot(ship) : nullptr;
        if (pilot) {
            auto fnBegin = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapBegin);
            auto fnEnd   = reinterpret_cast<FnSpecMapGetIter>(kAddrSpecMapEnd);
            auto fnNeq   = reinterpret_cast<FnSpecMapNeq>(kAddrSpecMapNeq);
            auto fnNext  = reinterpret_cast<FnSpecMapNext>(kAddrSpecMapNext);
            auto fnVal   = reinterpret_cast<FnSpecMapVal>(kAddrSpecMapVal);
            void* specMap = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;
            void* it = nullptr;
            void* endIt = nullptr;
            fnBegin(specMap, &it);
            fnEnd(specMap, &endIt);
            uint32_t guard = 0;
            while (fnNeq(&it, &endIt) && guard < 64u && outMsg.specialCount < kMaxSyncedSpecials) {
                void* spec = fnVal(&it);
                if (spec) {
                    void** vtbl = *reinterpret_cast<void***>(spec);
                    if (vtbl && vtbl[5]) {
                        const auto* sbytes = reinterpret_cast<const uint8_t*>(spec);
                        const uint32_t actionType = reinterpret_cast<FnSpecGetTypeId>(vtbl[5])(spec);
                        const int32_t charges = *reinterpret_cast<const int32_t*>(sbytes + 0xC0);
                        const float cd = *reinterpret_cast<const float*>(sbytes + 0xCC);
                        SpecialStateEntry& se = outMsg.specials[outMsg.specialCount++];
                        se.actionType = actionType;
                        se.charges = (charges < 0) ? 0 : charges;
                        se.cooldown = (std::isfinite(cd) && cd > 0.0f) ? cd : 0.0f;
                    }
                }
                fnNext(&it);
                ++guard;
            }
        }
        return outMsg.rocketCount > 0u || outMsg.specialCount > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteShipCombatHudStateSEH(void* ship, const MsgShipCombatHudSync& msg) {
    __try {
        if (!ship || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        bool anyApplied = false;
        const uint8_t rCount = (std::min)(msg.rocketCount, kMaxSyncedRocketSlots);
        for (uint8_t i = 0; i < rCount; ++i) {
            const RocketAmmoEntry& e = msg.rockets[i];
            void* mod = FindMountedModuleBySlotIndexSEH(ship, e.slotIndex);
            if (mod && IsWeaponToggleModuleSEH(mod)) {
                *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(mod) + 0x7A0) =
                    (e.ammoCount > 0) ? static_cast<int32_t>(e.ammoCount) : 0;
                anyApplied = true;
            }
        }
        const uint8_t sCount = (std::min)(msg.specialCount, kMaxSyncedSpecials);
        for (uint8_t i = 0; i < sCount; ++i) {
            const SpecialStateEntry& se = msg.specials[i];
            void* spec = FindPilotSpecialActionSEH(ship, se.actionType);
            if (spec) {
                auto* sbytes = reinterpret_cast<uint8_t*>(spec);
                *reinterpret_cast<int32_t*>(sbytes + 0xC0) = (se.charges >= 0) ? se.charges : 0;
                *reinterpret_cast<float*>(sbytes + 0xCC) =
                    (std::isfinite(se.cooldown) && se.cooldown >= 0.0f) ? se.cooldown : 0.0f;
                anyApplied = true;
            }
        }
        return anyApplied;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ExecuteRemoteSpecialSEH(void* casterShip, void* targetShip, uint32_t actionType, bool isComplex, bool isClientReplay) {
    __try {
        void* spec = FindPilotSpecialActionSEH(casterShip, actionType);
        if (!spec) return false;
        if (isComplex && !targetShip) return false;

        auto* sbytes = reinterpret_cast<uint8_t*>(spec);
        int32_t& charges = *reinterpret_cast<int32_t*>(sbytes + 0xC0);
        float& cooldown  = *reinterpret_cast<float*>(sbytes + 0xCC);
        if (isClientReplay) {
            cooldown = 0.0f;
            if (charges <= 0) {
                charges = 1;
            }
        } else if (charges > 0 && cooldown > 0.0f && cooldown <= 2.5f) {
            cooldown = 0.0f;
        }

        void** vtbl = *reinterpret_cast<void***>(spec);
        if (!vtbl || !vtbl[24]) return false;
        if (isComplex) {
            return reinterpret_cast<FnComplexSpecExec>(vtbl[24])(spec, targetShip) != 0;
        }
        reinterpret_cast<FnSimpleSpecExec>(vtbl[24])(spec);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ShouldSuppressAiSpecial(bool hostSync, bool arenaMode, bool hasMeta, uint32_t casterNetId) {
    if (!arenaMode || !hasMeta) return false;
    if (hostSync) {
        return IsFleet2NetId(casterNetId); // suppress Host AI from auto-casting Client's Fleet 2 specials
    }
    return IsFleet1NetId(casterNetId) || IsPirateWaveNetId(casterNetId); // suppress Client AI on Fleet 1 / Pirates
}

void NotifyExecutedSpecial(bool hostSync, bool arenaMode, uint32_t casterNetId, uint32_t targetNetId,
                           uint32_t actionType, bool isComplex) {
    if (hostSync) {
        MpSession::OnHostSpecialExecuted(casterNetId, targetNetId, actionType, isComplex);
    } else if (!arenaMode || IsFleet2NetId(casterNetId)) {
        MpSession::OnLocalClientSpecial(casterNetId, targetNetId, actionType, isComplex);
    }
}

int __fastcall Hook_ComplexSpecialExecuteBase(void* ecx, void*, void* targetShip) {
    if (!g_applyingRemoteSpecial) {
        const bool hostSync   = MpSession::IsHostSyncActive();
        const bool clientSync = MpSession::IsClientSyncActive();
        if (hostSync || clientSync) {
            const bool arenaMode = MpSession::IsArenaModeActive();
            uint32_t casterNetId = 0, actionType = 0;
            const bool hasMeta = TryReadSpecialMetaSEH(ecx, arenaMode, casterNetId, actionType);
            if (ShouldSuppressAiSpecial(hostSync, arenaMode, hasMeta, casterNetId)) {
                return 0;
            }
            const int ok = g_origComplexSpecBase(ecx, targetShip);
            if (ok != 0 && hasMeta) {
                uint32_t targetNetId = 0;
                if (TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(targetShip), arenaMode, targetNetId) &&
                    targetNetId != 0u) {
                    NotifyExecutedSpecial(hostSync, arenaMode, casterNetId, targetNetId, actionType, true);
                }
            }
            return ok;
        }
    }
    return g_origComplexSpecBase(ecx, targetShip);
}

int __fastcall Hook_SimpleSpecialExecuteBase(void* ecx, void*) {
    if (!g_applyingRemoteSpecial) {
        const bool hostSync   = MpSession::IsHostSyncActive();
        const bool clientSync = MpSession::IsClientSyncActive();
        if (hostSync || clientSync) {
            const bool arenaMode = MpSession::IsArenaModeActive();
            uint32_t casterNetId = 0, actionType = 0;
            const bool hasMeta = TryReadSpecialMetaSEH(ecx, arenaMode, casterNetId, actionType);
            if (ShouldSuppressAiSpecial(hostSync, arenaMode, hasMeta, casterNetId)) {
                return 0;
            }
            const int ok = g_origSimpleSpecBase(ecx);
            if (ok != 0 && hasMeta) {
                NotifyExecutedSpecial(hostSync, arenaMode, casterNetId, 0u, actionType, false);
            }
            return ok;
        }
    }
    return g_origSimpleSpecBase(ecx);
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

bool MpHooks::ApplyRemoteWeaponToggle(void* ship, uint8_t slotIndex, bool enabled) {
    g_applyingRemoteStance = true;
    const bool ok = ApplyRemoteWeaponToggleSEH(ship, slotIndex, enabled);
    g_applyingRemoteStance = false;
    return ok;
}

bool MpHooks::CollectShipCombatHudState(void* ship, uint32_t shipId, MsgShipCombatHudSync& outMsg) {
    return CollectShipCombatHudStateSEH(ship, shipId, outMsg);
}

bool MpHooks::ApplyRemoteShipCombatHudState(void* ship, const MsgShipCombatHudSync& msg) {
    return ApplyRemoteShipCombatHudStateSEH(ship, msg);
}

bool MpHooks::ReplayWeaponShot(const MsgWeaponShot& msg, void* localShooterShip) {
    void* projMgr = ResolveProjectileManager();
    if (!projMgr || !g_origSpawnShot) {
        return false;
    }
    EngineRefPoint refPt{};
    refPt.lastSoundTime = -9999.0f;
    refPt.parentNode = nullptr;
    refPt.pos[0] = msg.pos[0]; refPt.pos[1] = msg.pos[1]; refPt.pos[2] = msg.pos[2];
    refPt.quat[0] = msg.quat[0]; refPt.quat[1] = msg.quat[1]; refPt.quat[2] = msg.quat[2]; refPt.quat[3] = msg.quat[3];
    const uint32_t localShooterId = localShooterShip ? ReadLocalEntityIdSEH(reinterpret_cast<uintptr_t>(localShooterShip)) : 0u;
    g_applyingRemoteShot = true;
    const bool ok = ReplayWeaponShotSEH(projMgr, &refPt, msg, localShooterId);
    g_applyingRemoteShot = false;
    return ok;
}

bool MpHooks::ReplayMissileLaunch(const MsgMissileLaunch& msg, void* localOwnerShip, void* localTargetShip) {
    if (!g_origMissileLaunch || !localOwnerShip ||
        !msg.rocketName[0] || !msg.guidanceName[0] || !msg.warheadName[0]) {
        return false;
    }
    g_applyingRemoteShot = true;
    const bool ok = ReplayMissileLaunchSEH(msg, localOwnerShip, localTargetShip);
    g_applyingRemoteShot = false;
    return ok;
}

bool MpHooks::ExecuteRemoteSpecial(void* casterShip, void* targetShip, uint32_t actionType, bool isComplex, bool isClientReplay) {
    if (!casterShip || !g_origComplexSpecBase || !g_origSimpleSpecBase) {
        return false;
    }
    g_applyingRemoteSpecial = true;
    const bool ok = ExecuteRemoteSpecialSEH(casterShip, targetShip, actionType, isComplex, isClientReplay);
    g_applyingRemoteSpecial = false;
    return ok;
}

} // namespace swmp
