#include "MpHooksInternal.h"
#include "EscapePodHooks.h"
#include "../core/Logger.h"
#include "../net/MpSession.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_set>

namespace swmp::hooks_detail {

uintptr_t GetCarcassListHeadSEH() {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return 0;
        const uintptr_t sceneMgr = *reinterpret_cast<const uintptr_t*>(root + 0x18);
        if (!sceneMgr) return 0;
        const uintptr_t head = *reinterpret_cast<const uintptr_t*>(sceneMgr + 0x24);
        if (!head) return 0;
        return *reinterpret_cast<const uintptr_t*>(head + 0x08);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool TryStepCarcassNodeSEH(uintptr_t node, uintptr_t& outCarcass, uintptr_t& outNextNode) {
    __try {
        if (!node) return false;
        const uintptr_t itemPtr = *reinterpret_cast<const uintptr_t*>(node + 0x00);
        if (!itemPtr) return false;
        outCarcass = itemPtr - 8u;
        outNextNode = *reinterpret_cast<const uintptr_t*>(node + 0x08);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryParseMpTag(const char* name, uint32_t& outId) {
    if (!name || name[0] != 'M' || name[1] != 'P' || name[2] != '_') {
        return false;
    }
    uint32_t val = 0;
    const char* p = name + 3;
    if (*p < '0' || *p > '9') return false;
    while (*p >= '0' && *p <= '9') {
        val = val * 10u + static_cast<uint32_t>(*p - '0');
        ++p;
    }
    if (val == 0u || (*p != '\0' && *p != '_')) {
        return false;
    }
    outId = val;
    return true;
}

bool TryReadCarcassNetIdNoBodyCheckSEH(uintptr_t carcassPtr, bool arenaOnly, uint32_t& outId) {
    __try {
        if (!carcassPtr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);

        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);
        const char* name = fnCstr(base + 0x9C);
        uint32_t tagId = 0;
        if (TryParseMpTag(name, tagId)) {
            outId = tagId;
            return true;
        }
        if (arenaOnly) {
            return false;
        }

        const uint32_t id = *reinterpret_cast<const uint32_t*>(base + 0x94);
        if (id == 0u) return false;
        outId = id;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadCarcassNetIdSEH(uintptr_t carcassPtr, bool arenaOnly, uint32_t& outId) {
    __try {
        if (!carcassPtr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);
        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        if (!physBody || !odeBody) {
            return false;
        }
        return TryReadCarcassNetIdNoBodyCheckSEH(carcassPtr, arenaOnly, outId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsShipCarcassSEH(uintptr_t carcassPtr) {
    __try {
        if (!carcassPtr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);
        const uintptr_t cmdQvtbl = *reinterpret_cast<const uintptr_t*>(base + 0x4C0);
        if (!cmdQvtbl) return false;
        return *reinterpret_cast<const uintptr_t*>(cmdQvtbl + 0x10) == kAddrShipPushCmd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t ReadLocalEntityIdSEH(uintptr_t carcassPtr) {
    __try {
        if (!carcassPtr) return 0u;
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcassPtr) + 0x94);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool IsShipDockedSEH(void* carcass) {
    __try {
        if (!carcass) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(carcass);
        return *reinterpret_cast<const uint32_t*>(base + 0x20) == 0u &&
               *reinterpret_cast<const uint32_t*>(base + 0x838) == 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void UpdateDockedShipVitalsSEH(void* carcass, float curHP, float curShield, bool hasShield) {
    __try {
        if (!carcass) return;
        auto* base = reinterpret_cast<uint8_t*>(carcass);
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return;
        *reinterpret_cast<float*>(base + 0xD0) = curHP;
        if (hasShield && IsShipCarcassSEH(reinterpret_cast<uintptr_t>(carcass))) {
            *reinterpret_cast<float*>(base + 0xBE4) = curShield;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool TryReadShipStateSEH(uintptr_t carcassPtr, bool arenaOnly, LiveShipState& outState) {
    __try {
        uint32_t id = 0;
        if (!TryReadCarcassNetIdNoBodyCheckSEH(carcassPtr, arenaOnly, id)) {
            return false;
        }

        const auto* base = reinterpret_cast<const uint8_t*>(carcassPtr);
        const uint32_t bDead = *reinterpret_cast<const uint32_t*>(base + 0x20);
        const bool isShip = IsShipCarcassSEH(carcassPtr);
        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        const uint32_t inSpace = *reinterpret_cast<const uint32_t*>(base + 0x838);
        const bool isDocked = isShip && (bDead == 0u) && (inSpace == 0u);

        if (!isDocked && (!physBody || !odeBody)) {
            return false;
        }

        const float curHP = *reinterpret_cast<const float*>(base + 0xD0);
        const float curShield = isShip ? *reinterpret_cast<const float*>(base + 0xBE4) : 0.0f;

        outState.entityId = id;
        outState.curHP = curHP;
        outState.curShield = curShield;
        outState.hasShield = isShip;
        outState.bDead = (bDead != 0u);
        outState.bDocked = isDocked;

        if (isDocked) {
            outState.pos[0] = outState.pos[1] = outState.pos[2] = 0.0f;
            outState.quat[0] = outState.quat[1] = outState.quat[2] = 0.0f;
            outState.quat[3] = 1.0f;
            return true;
        }

        auto fnPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        auto fnOri = reinterpret_cast<FnGetOrientation>(kAddrGetOrientation);
        const float* pos = fnPos(reinterpret_cast<void*>(carcassPtr));
        const float* ori = fnOri(reinterpret_cast<void*>(carcassPtr));
        if (!pos || !ori) return false;

        outState.pos[0] = pos[0];
        outState.pos[1] = pos[1];
        outState.pos[2] = pos[2];
        outState.quat[0] = ori[0];
        outState.quat[1] = ori[1];
        outState.quat[2] = ori[2];
        outState.quat[3] = ori[3];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadShipTransformSEH(void* carcass, float outPos[3], float outQuat[4]) {
    __try {
        if (!carcass) return false;
        auto fnPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        auto fnOri = reinterpret_cast<FnGetOrientation>(kAddrGetOrientation);
        const float* pos = fnPos(carcass);
        const float* ori = fnOri(carcass);
        if (!pos || !ori) return false;
        outPos[0] = pos[0]; outPos[1] = pos[1]; outPos[2] = pos[2];
        if (outQuat) { outQuat[0] = ori[0]; outQuat[1] = ori[1]; outQuat[2] = ori[2]; outQuat[3] = ori[3]; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadIsDeadSEH(void* carcass) {
    __try {
        if (!carcass) return true;
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcass) + 0x20) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool KillShipNativeSEH(void* carcass) {
    __try {
        if (!carcass) return false;
        auto* base = reinterpret_cast<uint8_t*>(carcass);
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) {
            return false;
        }

        const bool isShip = IsShipCarcassSEH(reinterpret_cast<uintptr_t>(carcass));
        if (isShip) {
            *reinterpret_cast<float*>(base + 0xBE4) = 0.0f;
        }
        // Carcass::ApplyDamage clamps dmg to curHP; ensure curHP > 0 so the lethal transition executes natively.
        if (*reinterpret_cast<float*>(base + 0xD0) <= 0.0f) {
            *reinterpret_cast<float*>(base + 0xD0) = 1.0f;
        }

        if (isShip && g_origShipApplyDmg) {
            g_origShipApplyDmg(carcass, 999999.0f, 0u, 0u, 0u, 0u);
        } else if (g_origCarcassApplyDmg) {
            g_origCarcassApplyDmg(carcass, 999999.0f, 0u, 0u, 0u, 0u);
        }

        if (*reinterpret_cast<const uint32_t*>(base + 0x20) == 0u) {
            void** vtbl = *reinterpret_cast<void***>(carcass);
            *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
            if (vtbl) {
                auto fnDie = reinterpret_cast<FnDie>(vtbl[27]); // +0x6C
                if (fnDie) fnDie(carcass);
            }
        }
        *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyShipTransformAndHpSEH(void* carcass, const float pos[3], const float quat[4],
                                float curHP, float curShield, bool hasShield, bool remoteDead) {
    __try {
        if (!carcass) return;
        auto* base = reinterpret_cast<uint8_t*>(carcass);
        void** vtbl = *reinterpret_cast<void***>(carcass);
        if (!vtbl) return;

        const uint32_t localDead = *reinterpret_cast<const uint32_t*>(base + 0x20);
        if (localDead != 0u) return;
        // Do not overwrite/teleport a fighter while it is docked inside the Mothership hangar.
        if (*reinterpret_cast<const uint32_t*>(base + 0x838) == 0u) return;

        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        if (physBody && odeBody) {
            auto fnSetPos = reinterpret_cast<FnSetPosition>(vtbl[17]); // +0x44
            auto fnSetOri = reinterpret_cast<FnSetOrientation>(vtbl[18]); // +0x48
            if (fnSetPos) fnSetPos(carcass, pos, 0);
            if (fnSetOri) fnSetOri(carcass, quat, 0);
        }

        if (remoteDead) {
            MpHooks::KillShipNative(carcass);
        } else {
            *reinterpret_cast<float*>(base + 0xD0) = curHP;
            if (hasShield && IsShipCarcassSEH(reinterpret_cast<uintptr_t>(carcass))) {
                *reinterpret_cast<float*>(base + 0xBE4) = curShield;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool TryReadCarcassPosSEH(uintptr_t carcassPtr, float outPos[3]) {
    __try {
        if (!carcassPtr) return false;
        void* physBody = *reinterpret_cast<void* const*>(carcassPtr + 0x53C);
        if (!physBody) return false;
        auto fnGetPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        const float* p = fnGetPos(reinterpret_cast<void*>(carcassPtr));
        if (!p) return false;
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
            return false;
        }
        outPos[0] = p[0];
        outPos[1] = p[1];
        outPos[2] = p[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

float ReadCurHpSEH(void* carcass) {
    __try {
        return carcass ? *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(carcass) + 0xD0) : 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

void* FindCarcassByExactNameSEH(const char* targetName) {
    if (!targetName || !targetName[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        __try {
            if (carcass) {
                auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);
                const char* name = fnCstr(reinterpret_cast<const uint8_t*>(carcass) + 0x9C);
                if (name && std::strcmp(name, targetName) == 0) {
                    return reinterpret_cast<void*>(carcass);
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

void* FindCarcassByNetIdNoBodyCheckSEH(uint32_t targetNetId) {
    if (targetNetId == 0u) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        uint32_t id = 0;
        if (TryReadCarcassNetIdNoBodyCheckSEH(carcass, true, id) && id == targetNetId) {
            return reinterpret_cast<void*>(carcass);
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

bool TryRemapVariantBVoicePathSEH(const char* relVoicePath, char outBuf[260]) {
    __try {
        if (!relVoicePath || _strnicmp(relVoicePath, "MP_", 3) != 0) {
            return false;
        }
        const char* sep = nullptr;
        for (size_t i = 3; i < 64u && relVoicePath[i] != '\0'; ++i) {
            if (relVoicePath[i] == '\\' || relVoicePath[i] == '/') {
                sep = relVoicePath + i;
                break;
            }
        }
        if (!sep) return false;
        const size_t dirLen = static_cast<size_t>(sep - relVoicePath);
        if (dirLen < 6u || _strnicmp(sep - 2, "_B", 2) != 0) {
            return false;
        }
        const size_t baseLen = dirLen - 5u; // strip "MP_" prefix and "_B" suffix
        if (baseLen == 0u || baseLen > 32u) return false;
        const char* filePart = sep + 1;
        if (_strnicmp(filePart, relVoicePath, dirLen) != 0 || filePart[dirLen] != '_') {
            return false;
        }
        const char* rest = filePart + dirLen; // starts with '_'
        char baseName[40] = {};
        std::memcpy(baseName, relVoicePath + 3, baseLen);
        baseName[baseLen] = '\0';
        const int written = std::snprintf(outBuf, 260, "%s\\%s%s",
                                          baseName, baseName, rest);
        return (written > 0 && written < 260);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* __stdcall Hook_ResolveVoicePath(const char* relVoicePath) {
    char remapped[260] = {};
    if (TryRemapVariantBVoicePathSEH(relVoicePath, remapped)) {
        return g_origResolveVoicePath(remapped);
    }
    return g_origResolveVoicePath(relVoicePath);
}

bool TryReadModuleContainerSEH(uintptr_t ptr, LiveLootContainer& outLoot) {
    __try {
        if (!ptr) return false;
        const auto* base = reinterpret_cast<const uint8_t*>(ptr);
        const uint32_t vtbl = *reinterpret_cast<const uint32_t*>(base);
        if (vtbl != kVtblModuleContainer) return false;
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return false;
        void* physBody = *reinterpret_cast<void* const*>(base + 0x53C);
        void* odeBody  = *reinterpret_cast<void* const*>(base + 0x4C8);
        if (!physBody || !odeBody) return false;

        outLoot = {};
        outLoot.ptr = reinterpret_cast<void*>(ptr);
        if (!TryReadShipTransformSEH(outLoot.ptr, outLoot.pos, nullptr)) {
            return false;
        }
        const uint8_t* mod = *reinterpret_cast<const uint8_t* const*>(base + 0x864);
        if (EscapePodHooks::IsRescuePodModule(mod)) return false;
        if (mod && *reinterpret_cast<const uint32_t*>(mod + 0x418) == kVtblXmlInt) {
            const int32_t costVal = *reinterpret_cast<const int32_t*>(mod + 0x448);
            if (costVal > 0 && costVal <= 2000000) {
                outLoot.nativeCost = static_cast<uint32_t>(costVal);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* SpawnSyncedLootContainerSEH(const char* modName, const float pos[3]) {
    __try {
        if (!g_origCreateFloatMod || !modName || !modName[0] || !pos) return nullptr;
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return nullptr;
        void* modFactory = *reinterpret_cast<void* const*>(root + 0x38);
        if (!modFactory) return nullptr;

        void* container = g_origCreateFloatMod(modFactory, modName);
        if (!container && std::strcmp(modName, "Cargo_crate") != 0) {
            container = g_origCreateFloatMod(modFactory, "Cargo_crate");
        }
        if (!container) return nullptr;

        void** vtbl = *reinterpret_cast<void***>(container);
        if (vtbl) {
            auto fnSetPos = reinterpret_cast<FnSetPosition>(vtbl[17]); // +0x44
            if (fnSetPos) fnSetPos(container, pos, 1);
        }
        return container;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool RemoveLootContainerSEH(void* containerPtr) {
    __try {
        if (!containerPtr) return false;
        auto* base = reinterpret_cast<uint8_t*>(containerPtr);
        const uint32_t vtblVal = *reinterpret_cast<const uint32_t*>(base);
        if (vtblVal != kVtblModuleContainer) return false;
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return false;

        void** vtbl = *reinterpret_cast<void***>(containerPtr);
        *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
        if (vtbl) {
            auto fnDie = reinterpret_cast<FnDie>(vtbl[27]); // +0x6C
            if (fnDie) fnDie(containerPtr);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}


bool TryReadAllyShipRadarSEH(void* self, float outPos[3], float& outRadius, float& outResolution) {
    __try {
        if (!self) return false;
        void* ship = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(self) + 0x08);
        if (!ship) return false;
        const auto* bytes = reinterpret_cast<const uint8_t*>(ship);
        // Skip destroyed/deleted ships (+0x20 != 0) or ships docked inside hangar (+0x838 == 0)
        if (*reinterpret_cast<const uint32_t*>(bytes + 0x20) != 0) return false;
        if (*reinterpret_cast<const uint32_t*>(bytes + 0x838) == 0) return false;

        auto fnGetPos = reinterpret_cast<FnGetPosition>(kAddrGetPosition);
        const float* pos = fnGetPos(ship);
        if (!pos) return false;
        outPos[0] = pos[0];
        outPos[1] = pos[1];
        outPos[2] = pos[2];

        const float baseRange = *reinterpret_cast<const float*>(bytes + 0x0D24);
        const float baseRes   = *reinterpret_cast<const float*>(bytes + 0x0CEC);
        auto fnMaxRange = reinterpret_cast<FnShipGetMaxRadarRange>(kAddrShipGetMaxRadarRange);
        float maxRange = fnMaxRange(ship);
        if (!(maxRange > 1.0f) || maxRange > 5000.0f) maxRange = baseRange;
        if (!(maxRange > 1.0f) || maxRange > 5000.0f) return false;

        float effRes = (baseRes > 0.001f && baseRes < 5.0f) ? baseRes : 0.35f;
        // If a long-range RadarModule (e.g. BS_LRS1/2/3) extends range beyond hull base sensors,
        // match its sharper detection resolution so distant pirates are reliably revealed.
        if (maxRange > baseRange + 1.0f && effRes > 0.20f) {
            effRes = 0.20f;
        }

        outRadius     = maxRange;
        outResolution = effRes;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall Hook_ShipAttachedRadarCollect(void* self, void* /*edx*/, void* outVisibleList) {
    const int res = g_origShipAttachedRadarCollect ? g_origShipAttachedRadarCollect(self, outVisibleList) : 0;
    if (g_coopRadarSharingActive.load(std::memory_order_relaxed) && outVisibleList != nullptr) {
        float pos[3] = {};
        float radius = 0.0f;
        float resolution = 0.0f;
        if (TryReadAllyShipRadarSEH(self, pos, radius, resolution)) {
            NativeMapRadar mr{ kVtableMapRadar0, kVtableMapRadar1, pos[0], pos[1], pos[2], radius, resolution };
            reinterpret_cast<FnMapRadarCollect>(kAddrMapRadarCollect)(&mr, outVisibleList);
            if (!g_coopRadarScanLogged.exchange(true, std::memory_order_relaxed)) {
                MP_LOG_INFO("[CO-OP] Shared ally radar scan active (pos=%.1f,%.1f,%.1f radius=%.1f res=%.3f)",
                            pos[0], pos[1], pos[2], radius, resolution);
            }
        }
    }
    return res;
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

uint32_t MpHooks::CountLiveCarcasses() {
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t alive = 0;
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        LiveShipState st{};
        if (TryReadShipStateSEH(carcass, false, st) && !st.bDead) {
            ++alive;
        }
        node = nextNode;
        ++guard;
    }
    return alive;
}

void MpHooks::CollectShipStates(std::vector<LiveShipState>& outStates, bool arenaOnly) {
    outStates.clear();
    g_hostLocalIdToNetId.clear();
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        LiveShipState st{};
        if (TryReadShipStateSEH(carcass, arenaOnly, st)) {
            outStates.push_back(st);
            const uint32_t localId = ReadLocalEntityIdSEH(carcass);
            if (localId != 0u) {
                g_hostLocalIdToNetId[localId] = st.entityId;
            }
        }
        node = nextNode;
        ++guard;
    }
}

void MpHooks::BuildEntityMap(std::unordered_map<uint32_t, void*>& outMap, bool arenaOnly) {
    outMap.clear();
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        uint32_t id = 0;
        if (TryReadCarcassNetIdSEH(carcass, arenaOnly, id) ||
            (IsShipCarcassSEH(carcass) && IsShipDockedSEH(reinterpret_cast<void*>(carcass)) &&
             TryReadCarcassNetIdNoBodyCheckSEH(carcass, arenaOnly, id))) {
            outMap[id] = reinterpret_cast<void*>(carcass);
        }
        node = nextNode;
        ++guard;
    }
}

bool MpHooks::ReadShipTransform(void* carcass, float outPos[3], float outQuat[4]) {
    return TryReadShipTransformSEH(carcass, outPos, outQuat);
}

void MpHooks::ApplyShipTransformAndHp(void* carcass, const float pos[3], const float quat[4],
                                      float curHP, float curShield, bool hasShield, bool remoteDead) {
    ApplyShipTransformAndHpSEH(carcass, pos, quat, curHP, curShield, hasShield, remoteDead);
}

bool MpHooks::KillShipNative(void* carcass) {
    g_applyingRemoteDeath = true;
    const bool killed = KillShipNativeSEH(carcass);
    g_applyingRemoteDeath = false;
    return killed;
}

bool MpHooks::IsShipDocked(void* carcass) {
    return IsShipDockedSEH(carcass);
}

void MpHooks::UpdateDockedShipVitals(void* carcass, float curHP, float curShield, bool hasShield) {
    UpdateDockedShipVitalsSEH(carcass, curHP, curShield, hasShield);
}

void MpHooks::CollectLiveLootContainers(std::vector<LiveLootContainer>& outLoot) {
    outLoot.clear();
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        LiveLootContainer item{};
        if (TryReadModuleContainerSEH(carcass, item)) {
            auto it = g_lootNameByPtr.find(item.ptr);
            const char* srcName = (it != g_lootNameByPtr.end() && !it->second.empty())
                ? it->second.c_str()
                : "Cargo_crate";
            std::strncpy(item.moduleName, srcName, sizeof(item.moduleName) - 1);
            item.moduleName[sizeof(item.moduleName) - 1] = '\0';
            outLoot.push_back(item);
        }
        node = nextNode;
        ++guard;
    }
}

void* MpHooks::SpawnSyncedLootContainer(const char* moduleName, const float pos[3]) {
    g_applyingRemoteLoot = true;
    void* container = SpawnSyncedLootContainerSEH(moduleName, pos);
    g_applyingRemoteLoot = false;
    if (container && moduleName && moduleName[0]) {
        g_lootNameByPtr[container] = moduleName;
    }
    return container;
}

bool MpHooks::RemoveLootContainer(void* containerPtr) {
    g_applyingRemoteDeath = true;
    const bool ok = RemoveLootContainerSEH(containerPtr);
    g_applyingRemoteDeath = false;
    if (containerPtr) {
        g_lootNameByPtr.erase(containerPtr);
    }
    return ok;
}

void MpHooks::SetCoopRadarSharing(bool enabled) {
    g_coopRadarSharingActive.store(enabled, std::memory_order_release);
    if (enabled) {
        g_coopRadarScanLogged.store(false, std::memory_order_release);
    }
}

} // namespace swmp
