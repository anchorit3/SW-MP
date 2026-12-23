#include "EscapePodHooks.h"
#include "FleetTransfer.h"
#include "MpHooks.h"
#include "../core/Logger.h"
#include "../game/FleetProfile.h"
#include "../net/MpSession.h"

#include <MinHook.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace swmp::EscapePodHooks {

namespace {

// Verified StarWolves.exe (ImageBase=0x00400000, TS=0x430EFB16) addresses
constexpr uintptr_t kAddrGlobalRoot            = 0x006DA200;
constexpr uintptr_t kAddrStrCstr               = 0x00451880; // const char* __thiscall EngineString::c_str()
constexpr uintptr_t kAddrGetPosition           = 0x00592530; // const float* __thiscall Carcass::GetPosition()
constexpr uintptr_t kAddrCarcassApplyDamage    = 0x00592FE0; // float __thiscall Carcass::ApplyDamage(float, u32, u32, u32, u32)
constexpr uintptr_t kAddrShipApplyDamage       = 0x005A31B0; // float __thiscall Ship::ApplyDamage(float, u32, u32, u32, u32)
constexpr uintptr_t kAddrCreateFloatMod        = 0x0058E080; // void* __thiscall ModuleFactory::CreateFloatingModule(const char*)

constexpr uintptr_t kVtblModuleContainer       = 0x00665890;
constexpr uintptr_t kVtblRescuePodModule       = 0x00667278;

constexpr uintptr_t kAddrRescuePodSetPilot     = 0x005AD670; // void __thiscall IRescuePod::SetPilot(void* pilot)
constexpr uintptr_t kAddrRescuePodDetachPilot  = 0x005AD230; // void* __thiscall IRescuePod::DetachPilot()
constexpr uintptr_t kAddrRescuePodOnDestruction = 0x005AD270; // void __thiscall RescuePodModule::OnDestruction()
constexpr uintptr_t kAddrInventoryAddRescuePod = 0x0059D720; // int __thiscall Inventory::AddRescuePod(void* rescuePodMod)

constexpr uintptr_t kAddrPilotSetState         = 0x004E57A0; // void __thiscall Pilot::SetState(int32_t)
constexpr uintptr_t kAddrPilotGetGroupLink     = 0x004E6030; // void* __thiscall Pilot::GetPilotGroupLink()
constexpr uintptr_t kAddrPilotGetSideName      = 0x004E60E0; // const void* __thiscall Pilot::GetSideName()
constexpr uintptr_t kAddrGroupFindPilotSlot    = 0x00551CF0; // void* __thiscall GroupLike::FindOrCreatePilotSlot(void* pilot)
constexpr uintptr_t kAddrPilotSlotSetStatus    = 0x00548110; // void __thiscall PilotSlot::SetStatus(int32_t status)
constexpr uintptr_t kAddrObjMarkDeadAndRelease = 0x0048EB70; // int __thiscall ObjPlus1C::MarkDeadAndRelease()

constexpr uint32_t kDefaultGracePeriodMs       = 30000u;
constexpr float    kPartnerPickupRadius        = 120.0f;

using FnStrCstr                = const char* (__thiscall*)(const void*);
using FnGetPosition            = const float* (__thiscall*)(void*);
using FnSetPosition            = void         (__thiscall*)(void*, const float*, uint32_t);
using FnDie                    = void         (__thiscall*)(void*);
using FnApplyDamage            = float        (__thiscall*)(void*, float, uint32_t, uint32_t, uint32_t, uint32_t);
using FnCreateFloatMod         = void*        (__thiscall*)(void*, const char*);

using FnRescuePodSetPilot      = void         (__thiscall*)(void*, void*);
using FnRescuePodDetachPilot   = void*        (__thiscall*)(void*);
using FnRescuePodOnDestruction = void         (__thiscall*)(void*);
using FnInventoryAddRescuePod  = int          (__thiscall*)(void*, void*);

using FnPilotSetState          = void         (__thiscall*)(void*, int32_t);
using FnPilotGetGroupLink      = void*        (__thiscall*)(void*);
using FnPilotGetSideName       = const void*  (__thiscall*)(void*);
using FnGroupFindPilotSlot     = void*        (__thiscall*)(void*, void*);
using FnPilotSlotSetStatus     = void         (__thiscall*)(void*, int32_t);
using FnObjMarkDeadAndRelease  = int          (__thiscall*)(void*);

struct TrackedRescuePod {
    uint32_t    podNetId = 0;
    void*       modulePtr = nullptr;     // RescuePodModule*
    void*       containerPtr = nullptr;  // ModuleContainer*
    void*       pilotPtr = nullptr;      // Pilot*
    std::string pilotId;
    std::string ownerSide;
    uint8_t     ownerTeam = 1;           // 1 = Host/P1 ("Player"), 2 = Partner/P2 ("MP_Ally_Team")
    ULONGLONG   spawnTimeMs = 0;
    bool        combatKilled = false;
    bool        pickedUp = false;
    bool        destroyed = false;
    bool        announcedToNet = false;
    bool        loggedGraceBlock = false;
    bool        isClientProxy = false;
    uint32_t    collectorNetId = 0;
};

FnRescuePodSetPilot      g_origSetPilot = nullptr;
FnRescuePodOnDestruction g_origOnDestruction = nullptr;
FnInventoryAddRescuePod  g_origAddRescuePod = nullptr;

bool g_installed = false;
std::mutex g_podMutex;
std::vector<TrackedRescuePod> g_pods;
uint32_t g_nextPodNetId = 1u;

std::atomic<uint32_t> g_gracePeriodMs{kDefaultGracePeriodMs};
std::atomic<bool> g_spawningClientProxy{false};
std::atomic<bool> g_suppressPodDestruction{false};

std::mutex g_pathMutex;
std::wstring g_customProfilePath;
std::atomic<PermadeathCallback> g_permadeathCallback{nullptr};

bool EqualsIgnoreCase(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool EqualsIgnoreCaseStr(const std::string& a, const std::string& b) {
    return EqualsIgnoreCase(a.c_str(), b.c_str());
}

void CopySafeCstr(const char* src, char* dst, size_t dstCap) {
    if (!dst || dstCap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    __try {
        size_t i = 0;
        for (; i + 1 < dstCap && src[i] != '\0'; ++i) {
            dst[i] = src[i];
        }
        dst[i] = '\0';
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
    }
}

void ReadEngineStringSEH(const void* engineStrPtr, char* dst, size_t dstCap) {
    if (!dst || dstCap == 0) return;
    dst[0] = '\0';
    if (!engineStrPtr) return;
    __try {
        const char* s = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(engineStrPtr);
        if (s) {
            CopySafeCstr(s, dst, dstCap);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
    }
}

std::wstring GetDllDirectoryPath() {
    HMODULE hm = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&Install),
        &hm);
    wchar_t buf[MAX_PATH] = {};
    if (hm && GetModuleFileNameW(hm, buf, MAX_PATH) > 0) {
        wchar_t* slash = wcsrchr(buf, L'\\');
        if (slash) {
            *slash = L'\0';
            return std::wstring(buf);
        }
    }
    return L".";
}

uint32_t ReadGraceEnvOrDefault() {
    char buf[32] = {};
    if (GetEnvironmentVariableA("SW_MP_POD_GRACE_MS", buf, sizeof(buf)) > 0 && buf[0] != '\0') {
        char* end = nullptr;
        const unsigned long val = std::strtoul(buf, &end, 10);
        if (end != buf && val <= 600000ul) {
            return static_cast<uint32_t>(val);
        }
    }
    return kDefaultGracePeriodMs;
}

std::wstring ResolveActiveProfilePath() {
    {
        std::lock_guard<std::mutex> lock(g_pathMutex);
        if (!g_customProfilePath.empty()) {
            return g_customProfilePath;
        }
    }
    return FleetTransfer::GetDefaultSpikeProfilePath();
}

void PersistPilotPermadeath(const std::string& pilotId) {
    if (pilotId.empty()) return;
    const std::wstring path = ResolveActiveProfilePath();
    FleetProfile fp{};
    if (!LoadFleetProfileFromFile(path, fp)) {
        MP_LOG_INFO("[POD] Permadeath not persisted to file (no existing profile at %ls)", path.c_str());
        return;
    }
    bool found = false;
    for (auto& p : fp.pilots) {
        if (EqualsIgnoreCaseStr(p.pilotId, pilotId)) {
            p.dead = true;
            found = true;
            break;
        }
    }
    if (!found) {
        FleetPilotProfile np{};
        np.pilotId = pilotId;
        np.dead = true;
        fp.pilots.push_back(std::move(np));
    }
    ++fp.revision;
    if (SaveFleetProfileToFile(path, fp)) {
        MP_LOG_INFO("[POD] PERMADEATH SAVED immediately: pilot='%s' dead=1 rev=%u (%ls)",
                    pilotId.c_str(), fp.revision, path.c_str());
    } else {
        MP_LOG_ERROR("[POD] Failed to write permadeath profile to %ls", path.c_str());
    }
}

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

bool IsCarcassAliveSEH(void* carcass) {
    if (!carcass) return false;
    __try {
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcass) + 0x20) == 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

float ReadCarcassHpSEH(void* carcass) {
    if (!carcass) return 0.0f;
    __try {
        return *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(carcass) + 0xD0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

bool ReadCarcassPositionSEH(void* carcass, float outPos[3]) {
    if (!carcass || !outPos) return false;
    __try {
        const float* p = reinterpret_cast<FnGetPosition>(kAddrGetPosition)(carcass);
        if (!p) return false;
        outPos[0] = p[0];
        outPos[1] = p[1];
        outPos[2] = p[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SetCarcassPositionSEH(void* carcass, const float pos[3]) {
    if (!carcass || !pos) return false;
    __try {
        void** vtbl = *reinterpret_cast<void***>(carcass);
        if (!vtbl || !vtbl[17]) return false; // +0x44 SetPosition
        reinterpret_cast<FnSetPosition>(vtbl[17])(carcass, pos, 1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadRescuePodFromContainerSEH(void* container, void*& outModulePtr) {
    outModulePtr = nullptr;
    if (!container) return false;
    __try {
        const auto* base = reinterpret_cast<const uint8_t*>(container);
        if (*reinterpret_cast<const uint32_t*>(base) != kVtblModuleContainer) return false;
        void* mod = *reinterpret_cast<void* const*>(base + 0x864);
        if (!mod) return false;
        if (*reinterpret_cast<const uint32_t*>(mod) != kVtblRescuePodModule) return false;
        outModulePtr = mod;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindContainerForRescuePodSEH(void* rescuePodMod) {
    if (!rescuePodMod) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        void* mod = nullptr;
        if (ReadRescuePodFromContainerSEH(reinterpret_cast<void*>(carcass), mod) && mod == rescuePodMod) {
            return reinterpret_cast<void*>(carcass);
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

bool TryParseMpTagId(const char* name, uint32_t& outId) {
    if (!name || name[0] != 'M' || name[1] != 'P' || name[2] != '_') return false;
    const char* p = name + 3;
    if (*p < '0' || *p > '9') return false;
    uint32_t val = 0;
    while (*p >= '0' && *p <= '9') {
        val = val * 10u + static_cast<uint32_t>(*p - '0');
        ++p;
    }
    if (val == 0u || (*p != '\0' && *p != '_')) return false;
    outId = val;
    return true;
}

void* FindPartnerMothershipSEH() {
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        __try {
            if (carcass) {
                const auto* base = reinterpret_cast<const uint8_t*>(carcass);
                const uint32_t bDead = *reinterpret_cast<const uint32_t*>(base + 0x20);
                const uint32_t dying = *reinterpret_cast<const uint32_t*>(base + 0x510);
                if (bDead == 0u && dying == 0u) {
                    char name[64] = {};
                    ReadEngineStringSEH(base + 0x9C, name, sizeof(name));
                    uint32_t tagId = 0;
                    if (std::strcmp(name, "MP_PARTNER_BASE") == 0 ||
                        (TryParseMpTagId(name, tagId) && tagId == 2001u)) {
                        return reinterpret_cast<void*>(carcass);
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

bool ReadPilotInfoSEH(void* pilot, char outPilotId[128], char outSide[64], bool& outAlive) {
    outPilotId[0] = '\0';
    outSide[0] = '\0';
    outAlive = false;
    if (!pilot) return false;
    __try {
        const auto* pBytes = reinterpret_cast<const uint8_t*>(pilot);
        outAlive = (*reinterpret_cast<const int32_t*>(pBytes + 0x20) == 0);
        ReadEngineStringSEH(pBytes + 0x9C, outPilotId, 128);
        const void* sideStr = reinterpret_cast<FnPilotGetSideName>(kAddrPilotGetSideName)(pilot);
        ReadEngineStringSEH(sideStr, outSide, 64);
        return outPilotId[0] != '\0';
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindLocalPilotByIdSEH(const char* targetPilotId) {
    if (!targetPilotId || targetPilotId[0] == '\0') return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    // Also check TeamManager / Hangar via FleetTransfer? Wait: an ejected pilot has NO Carcass,
    // so check PlayerTeam's BigShipHangar or tracked pilots in g_pods first!
    (void)node;
    (void)guard;
    return nullptr;
}

bool DetachPilotFromModuleAndMarkRescuedSEH(void* rescuePodMod, void* pilotPtr, bool restoreGroupSlot) {
    __try {
        if (rescuePodMod) {
            void* iRescuePod = reinterpret_cast<uint8_t*>(rescuePodMod) + 0x4D0;
            reinterpret_cast<FnRescuePodDetachPilot>(kAddrRescuePodDetachPilot)(iRescuePod);
        }
        if (pilotPtr && *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(pilotPtr) + 0x20) == 0) {
            reinterpret_cast<FnPilotSetState>(kAddrPilotSetState)(pilotPtr, 1);
            if (restoreGroupSlot) {
                void* link = reinterpret_cast<FnPilotGetGroupLink>(kAddrPilotGetGroupLink)(pilotPtr);
                if (link) {
                    void* slot = reinterpret_cast<FnGroupFindPilotSlot>(kAddrGroupFindPilotSlot)(link, pilotPtr);
                    if (slot) {
                        reinterpret_cast<FnPilotSlotSetStatus>(kAddrPilotSlotSetStatus)(slot, 4);
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool DestroyModuleObjectSEH(void* rescuePodMod) {
    if (!rescuePodMod) return false;
    __try {
        void* objPlus1C = reinterpret_cast<uint8_t*>(rescuePodMod) + 0x1C;
        reinterpret_cast<FnObjMarkDeadAndRelease>(kAddrObjMarkDeadAndRelease)(objPlus1C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool KillContainerQuietlySEH(void* containerPtr) {
    if (!containerPtr) return false;
    __try {
        auto* base = reinterpret_cast<uint8_t*>(containerPtr);
        if (*reinterpret_cast<const uint32_t*>(base) != kVtblModuleContainer) return false;
        if (*reinterpret_cast<const uint32_t*>(base + 0x20) != 0u) return false;
        *reinterpret_cast<float*>(base + 0xD0) = 0.0f;
        void** vtbl = *reinterpret_cast<void***>(containerPtr);
        if (vtbl && vtbl[27]) {
            reinterpret_cast<FnDie>(vtbl[27])(containerPtr);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* SpawnSyncedPodContainerSEH(const float pos[3]) {
    if (!pos) return nullptr;
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return nullptr;
        void* modFactory = *reinterpret_cast<void* const*>(root + 0x38);
        if (!modFactory) return nullptr;
        void* container = reinterpret_cast<FnCreateFloatMod>(kAddrCreateFloatMod)(modFactory, "rescuePod");
        if (!container) return nullptr;
        SetCarcassPositionSEH(container, pos);
        return container;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int FindTrackedIndexByModuleLocked(const void* modPtr) {
    for (int i = static_cast<int>(g_pods.size()) - 1; i >= 0; --i) {
        if (g_pods[static_cast<size_t>(i)].modulePtr == modPtr) {
            return i;
        }
    }
    return -1;
}

int FindTrackedIndexByNetIdLocked(uint32_t podNetId) {
    for (int i = static_cast<int>(g_pods.size()) - 1; i >= 0; --i) {
        if (g_pods[static_cast<size_t>(i)].podNetId == podNetId) {
            return i;
        }
    }
    return -1;
}

void RescuePodByCollector(size_t idx, uint32_t collectorNetId) {
    void* modulePtr = nullptr;
    void* containerPtr = nullptr;
    void* pilotPtr = nullptr;
    uint32_t podNetId = 0;
    std::string pilotId;
    std::string ownerSide;
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        if (idx >= g_pods.size()) return;
        auto& pod = g_pods[idx];
        if (pod.pickedUp || pod.destroyed) return;
        pod.pickedUp = true;
        pod.collectorNetId = collectorNetId;
        modulePtr = pod.modulePtr;
        containerPtr = pod.containerPtr;
        pilotPtr = pod.pilotPtr;
        podNetId = pod.podNetId;
        pilotId = pod.pilotId;
        ownerSide = pod.ownerSide;
    }

    const bool restoreGroupSlot = EqualsIgnoreCaseStr(ownerSide, "Player");
    g_suppressPodDestruction.store(true, std::memory_order_release);
    DetachPilotFromModuleAndMarkRescuedSEH(modulePtr, pilotPtr, restoreGroupSlot);
    if (!containerPtr && modulePtr) {
        containerPtr = FindContainerForRescuePodSEH(modulePtr);
    }
    if (containerPtr) {
        KillContainerQuietlySEH(containerPtr);
    } else if (modulePtr) {
        DestroyModuleObjectSEH(modulePtr);
    }
    g_suppressPodDestruction.store(false, std::memory_order_release);

    MP_LOG_INFO("[POD] Pilot '%s' rescued by Mothership #%u (RescuePod #%u)",
                pilotId.c_str(), collectorNetId, podNetId);
    if (MpSession::IsHostSyncActive()) {
        MpSession::OnHostRescuePodPickedUp(podNetId, collectorNetId, pilotId.c_str());
    }
}

void __fastcall Hook_RescuePodSetPilot(void* iRescuePod, void*, void* pilot) {
    if (g_origSetPilot) {
        g_origSetPilot(iRescuePod, pilot);
    }
    if (!iRescuePod || !pilot || g_spawningClientProxy.load(std::memory_order_acquire)) {
        return;
    }

    void* modulePtr = reinterpret_cast<uint8_t*>(iRescuePod) - 0x4D0;
    char pilotId[128] = {};
    char side[64] = {};
    bool alive = false;
    if (!ReadPilotInfoSEH(pilot, pilotId, side, alive) || !alive) {
        return;
    }

    const bool isPlayer = EqualsIgnoreCase(side, "Player");
    const bool isAlly   = EqualsIgnoreCase(side, "MP_Ally_Team");
    if (!isPlayer && !isAlly) {
        return; // Leave AI enemy/neutral pilots untouched (vanilla prisoner/eject behavior)
    }

    // Track ejection ONLY on Host or non-sync singleplayer; Client receives authoritative RescuePodSpawn from Host
    if (MpSession::IsClientSyncActive()) {
        return;
    }

    void* containerPtr = FindContainerForRescuePodSEH(modulePtr);
    uint32_t netId = 0;
    const uint32_t graceMs = g_gracePeriodMs.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        const int existing = FindTrackedIndexByModuleLocked(modulePtr);
        if (existing >= 0) {
            auto& pod = g_pods[static_cast<size_t>(existing)];
            pod.pilotPtr = pilot;
            pod.pilotId = pilotId;
            pod.ownerSide = side;
            pod.ownerTeam = isPlayer ? 1u : 2u;
            pod.spawnTimeMs = GetTickCount64();
            if (!pod.containerPtr) pod.containerPtr = containerPtr;
            netId = pod.podNetId;
        } else {
            TrackedRescuePod pod{};
            pod.podNetId = g_nextPodNetId++;
            pod.modulePtr = modulePtr;
            pod.containerPtr = containerPtr;
            pod.pilotPtr = pilot;
            pod.pilotId = pilotId;
            pod.ownerSide = side;
            pod.ownerTeam = isPlayer ? 1u : 2u;
            pod.spawnTimeMs = GetTickCount64();
            netId = pod.podNetId;
            g_pods.push_back(std::move(pod));
        }
    }

    MP_LOG_INFO("[POD] Pilot '%s' (side=%s) ejected into RescuePod #%u (grace=%u ms, container=0x%p)",
                pilotId, side, netId, graceMs, containerPtr);
}

int __fastcall Hook_InventoryAddRescuePod(void* inv, void*, void* rescuePodMod) {
    if (!rescuePodMod) {
        return g_origAddRescuePod ? g_origAddRescuePod(inv, rescuePodMod) : 0;
    }

    bool tracked = false;
    bool isClientProxy = false;
    bool isPlayerOwned = false;
    uint32_t podNetId = 0;
    void* pilotPtr = nullptr;
    std::string pilotId;
    size_t trackedIdx = 0;

    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        const int idx = FindTrackedIndexByModuleLocked(rescuePodMod);
        if (idx >= 0) {
            trackedIdx = static_cast<size_t>(idx);
            const auto& pod = g_pods[trackedIdx];
            if (!pod.pickedUp && !pod.destroyed) {
                tracked = true;
                isClientProxy = pod.isClientProxy;
                isPlayerOwned = EqualsIgnoreCaseStr(pod.ownerSide, "Player");
                podNetId = pod.podNetId;
                pilotPtr = pod.pilotPtr;
                pilotId = pod.pilotId;
            }
        }
    }

    if (!tracked) {
        return g_origAddRescuePod ? g_origAddRescuePod(inv, rescuePodMod) : 0;
    }

    if (isClientProxy) {
        {
            std::lock_guard<std::mutex> lock(g_podMutex);
            if (trackedIdx < g_pods.size()) {
                g_pods[trackedIdx].pickedUp = true;
                g_pods[trackedIdx].collectorNetId = 2001u;
            }
        }
        g_suppressPodDestruction.store(true, std::memory_order_release);
        DetachPilotFromModuleAndMarkRescuedSEH(rescuePodMod, nullptr, false);
        DestroyModuleObjectSEH(rescuePodMod);
        g_suppressPodDestruction.store(false, std::memory_order_release);

        MP_LOG_INFO("[POD] Client Mothership #2001 scooped proxy RescuePod #%u ('%s') -> requesting Host pickup",
                    podNetId, pilotId.c_str());
        MpSession::OnClientRescuePodPickupReq(podNetId, 2001u);
        return 1;
    }

    // Host or Singleplayer Mothership #1001 TractorBeam pickup
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        if (trackedIdx < g_pods.size()) {
            g_pods[trackedIdx].pickedUp = true;
            g_pods[trackedIdx].collectorNetId = 1001u;
        }
    }

    if (isPlayerOwned && g_origAddRescuePod) {
        g_suppressPodDestruction.store(true, std::memory_order_release);
        const int res = g_origAddRescuePod(inv, rescuePodMod);
        g_suppressPodDestruction.store(false, std::memory_order_release);
        MP_LOG_INFO("[POD] Pilot '%s' rescued by Mothership #1001 (native TractorBeam)", pilotId.c_str());
        if (MpSession::IsHostSyncActive()) {
            MpSession::OnHostRescuePodPickedUp(podNetId, 1001u, pilotId.c_str());
        }
        return res;
    }

    // Partner's ("MP_Ally_Team") pod picked up by Host's Mothership:
    // Intercept BEFORE vanilla Inventory::AddRescuePod puts the ally into cargo as a prisoner!
    g_suppressPodDestruction.store(true, std::memory_order_release);
    DetachPilotFromModuleAndMarkRescuedSEH(rescuePodMod, pilotPtr, false);
    DestroyModuleObjectSEH(rescuePodMod);
    g_suppressPodDestruction.store(false, std::memory_order_release);

    MP_LOG_INFO("[POD] Partner pilot '%s' rescued by Mothership #1001 (RescuePod #%u)",
                pilotId.c_str(), podNetId);
    if (MpSession::IsHostSyncActive()) {
        MpSession::OnHostRescuePodPickedUp(podNetId, 1001u, pilotId.c_str());
    }
    return 1;
}

void* ReadRescuePodPilotPtrSEH(void* rescuePodMod) {
    if (!rescuePodMod) return nullptr;
    __try {
        return *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(rescuePodMod) + 0x4D4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void __fastcall Hook_RescuePodOnDestruction(void* rescuePodMod, void*) {
    bool triggerPermadeath = false;
    uint32_t podNetId = 0;
    uint8_t ownerTeam = 1u;
    std::string pilotId;

    if (!g_suppressPodDestruction.load(std::memory_order_acquire) && rescuePodMod) {
        void* mPilot = ReadRescuePodPilotPtrSEH(rescuePodMod);
        if (mPilot) {
            std::lock_guard<std::mutex> lock(g_podMutex);
            const int idx = FindTrackedIndexByModuleLocked(rescuePodMod);
            if (idx >= 0) {
                auto& pod = g_pods[static_cast<size_t>(idx)];
                if (!pod.pickedUp && !pod.destroyed && pod.combatKilled && !pod.isClientProxy) {
                    pod.destroyed = true;
                    triggerPermadeath = true;
                    podNetId = pod.podNetId;
                    ownerTeam = pod.ownerTeam;
                    pilotId = pod.pilotId;
                }
            }
        }
    }

    if (triggerPermadeath) {
        MP_LOG_INFO("[POD] PERMADEATH: RescuePod #%u for pilot '%s' destroyed in combat!",
                    podNetId, pilotId.c_str());
        PersistPilotPermadeath(pilotId);
        if (auto cb = g_permadeathCallback.load(std::memory_order_acquire)) {
            cb(ownerTeam, pilotId.c_str());
        }
        if (MpSession::IsHostSyncActive()) {
            MpSession::OnHostRescuePodDestroyed(podNetId, pilotId.c_str());
        }
    }

    if (g_origOnDestruction) {
        g_origOnDestruction(rescuePodMod);
    }
}

// ============================================================================
// Automated Live In-Engine Spike 2 E2E Verification (SW_MP_SPIKE2_TEST=1)
// ============================================================================

namespace Spike2Test {

enum class Stage {
    Inactive = 0,
    BootWaitArena,
    WaitMapLoaded,
    Stage1SpawnFleet,
    Stage2WaitPodAndTestGrace,
    Stage3PartnerPickup,
    Stage4KillCorsairAndDestroyPod,
    Done,
};

bool IsEnabled() {
    static int s_enabled = -1;
    if (s_enabled < 0) {
        char buf[16] = {};
        s_enabled = (GetEnvironmentVariableA("SW_MP_SPIKE2_TEST", buf, sizeof(buf)) > 0 &&
                     std::strcmp(buf, "1") == 0) ? 1 : 0;
    }
    return s_enabled == 1;
}

Stage g_stage = Stage::Inactive;
ULONGLONG g_stageAtMs = 0;
uint32_t g_acePodNetId = 0;
uint32_t g_corsairPodNetId = 0;
bool g_corsairDamageSent = false;

void Fail(const char* reason) {
    MP_LOG_ERROR("[SPIKE2-E2E] RESULT: FAIL - %s", reason ? reason : "unknown");
    g_stage = Stage::Done;
    ExitProcess(1);
}

void* FindShipByPilotIdSEH(const char* targetPilotId) {
    if (!targetPilotId || !targetPilotId[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        __try {
            if (carcass) {
                const auto* base = reinterpret_cast<const uint8_t*>(carcass);
                const uintptr_t cmdQ = *reinterpret_cast<const uintptr_t*>(base + 0x4C0);
                // ShipCarcass check + alive
                if (cmdQ && *reinterpret_cast<const uintptr_t*>(cmdQ + 0x10) == 0x005A4AA0 &&
                    *reinterpret_cast<const uint32_t*>(base + 0x20) == 0u) {
                    using FnShipGetPilot = void* (__thiscall*)(void*);
                    void* pilot = reinterpret_cast<FnShipGetPilot>(0x005A1410)(reinterpret_cast<void*>(carcass));
                    if (pilot) {
                        char pid[128] = {};
                        ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(pilot) + 0x9C, pid, sizeof(pid));
                        if (EqualsIgnoreCase(pid, targetPilotId)) {
                            return reinterpret_cast<void*>(carcass);
                        }
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        node = nextNode;
        ++guard;
    }
    return nullptr;
}

float ApplyNativeCarcassDamageSEH(uintptr_t addr, void* target, float dmg, uint32_t dmgType = 0u) {
    if (!target) return -1.0f;
    __try {
        return reinterpret_cast<FnApplyDamage>(addr)(target, dmg, dmgType, 0, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1.0f;
    }
}

uint32_t ReadCarcassDyingSEH(void* carcass) {
    if (!carcass) return 0u;
    __try {
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcass) + 0x510);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool CheckProfilePilotDead(const wchar_t* path, const char* pilotId, bool& outFound, bool& outDead) {
    outFound = false;
    outDead = false;
    FleetProfile fp{};
    if (!LoadFleetProfileFromFile(path, fp)) return false;
    for (const auto& p : fp.pilots) {
        if (EqualsIgnoreCaseStr(p.pilotId, pilotId)) {
            outFound = true;
            outDead = p.dead;
            return true;
        }
    }
    return true;
}

void Tick() {
    if (!IsEnabled()) return;

    const ULONGLONG now = GetTickCount64();
    if (g_stage == Stage::Inactive) {
        g_stage = Stage::BootWaitArena;
        g_stageAtMs = now;
        const std::wstring profilePath = GetDllDirectoryPath() + L"\\spike2_test.profile";
        DeleteFileW(profilePath.c_str());
        SetPermadeathProfilePath(profilePath);
        if (GetGracePeriodMs() == kDefaultGracePeriodMs) {
            SetGracePeriodMs(2500u);
        }
        MP_LOG_INFO("[SPIKE2-E2E] Starting automated live RescuePod test (grace=%u ms, profile=%ls)",
                    GetGracePeriodMs(), profilePath.c_str());
    }

    if (g_stage >= Stage::Stage1SpawnFleet && g_stage < Stage::Done &&
        MpHooks::GetCurrentPauseMode() <= 0) {
        MpHooks::ApplyRemotePause(1);
    }

    switch (g_stage) {
    case Stage::BootWaitArena:
        if (MpHooks::IsEmptyArenaMapLoaded()) {
            g_stage = Stage::WaitMapLoaded;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for mp_arena load");
        }
        break;

    case Stage::WaitMapLoaded:
        if (MpHooks::IsArenaReadyForSpawn() && (now - g_stageAtMs >= 1500u)) {
            g_stage = Stage::Stage1SpawnFleet;
            g_stageAtMs = now;
        }
        break;

    case Stage::Stage1SpawnFleet: {
        // Place Mothership at (0,0,0), Partner Mothership at (-1200,0,0), Ace at (400,0,0), Corsair at (750,0,0)
        // so player TractorBeam never grabs pods accidentally before we test grace & partner pickup.
        static constexpr const char* kSetupLua =
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "local ms = CreateCarcass(\"mothership\", Vector3(0, 0, 0), Vector3(0, 0, 1))\n"
            "local hero = CreatePilot(\"Hero\")\n"
            "ms:AssignPilot(hero)\n"
            "local msFlt = pGrp:CreateFlight(PLAYER_MOTHERSHIP)\n"
            "msFlt:AddShip(ms)\n"
            "local f1 = CreateCarcass(\"excalibur_pl0\", Vector3(400, 0, 0), Vector3(0, 0, 1))\n"
            "local ace = CreatePilot(\"Ace\")\n"
            "f1:AssignPilot(ace)\n"
            "local fl1 = pGrp:CreateFlight(\"SPIKE2_ACE\")\n"
            "fl1:AddShip(f1)\n"
            "local f2 = CreateCarcass(\"stormcrow_pl0\", Vector3(750, 0, 0), Vector3(0, 0, 1))\n"
            "local cor = CreatePilot(\"Corsair\")\n"
            "f2:AssignPilot(cor)\n"
            "local fl2 = pGrp:CreateFlight(\"SPIKE2_CORSAIR\")\n"
            "fl2:AddShip(f2)\n"
            "local aTeam = CreateTeam(\"MP_Ally_Team\")\n"
            "local aGrp = aTeam:CreateGroup(\"MP_Ally_Group\")\n"
            "SetInitTeamRelation(pTeam, aTeam, RELATION_FRIEND)\n"
            "SetInitTeamRelation(aTeam, pTeam, RELATION_FRIEND)\n"
            "SetGroupRelation(pGrp, aGrp, RELATION_FRIEND)\n"
            "SetGroupRelation(aGrp, pGrp, RELATION_FRIEND)\n"
            "local pms = CreateCarcass(\"mothership\", Vector3(-1200, 0, 0), Vector3(0, 0, 1))\n"
            "pms:SetName(\"MP_PARTNER_BASE\")\n"
            "local bp = CreatePilot(\"BasePilot\")\n"
            "pms:AssignPilot(bp)\n"
            "local afl = aGrp:CreateFlight(\"MP_PARTNER_FLT\")\n"
            "afl:AddShip(pms)\n";
        if (!MpHooks::RunLuaString(kSetupLua)) {
            Fail("Stage 1 Lua fleet setup failed");
            return;
        }
        FleetProfile fp{};
        if (!FleetTransfer::ExportLocalPlayerFleet(fp) || fp.pilots.size() < 3) {
            Fail("Stage 1 ExportLocalPlayerFleet failed or < 3 pilots");
            return;
        }
        const std::wstring profilePath = GetPermadeathProfilePath();
        if (!SaveFleetProfileToFile(profilePath, fp)) {
            Fail("Stage 1 SaveFleetProfileToFile failed");
            return;
        }

        // Unpause simulation (1x) so ship death explosion ticks through to TryEject!
        MpHooks::ApplyRemotePause(1);

        // Destroy Ace's fighter to trigger native ejection into RescuePod (dmgType=3 bypasses shields)
        void* aceShip = FindShipByPilotIdSEH("Ace");
        if (!aceShip) {
            Fail("Stage 1 could not find Ace fighter");
            return;
        }
        ApplyNativeCarcassDamageSEH(kAddrShipApplyDamage, aceShip, 99999.0f, 3u);
        MP_LOG_INFO("[SPIKE2-E2E] Stage 1: Spawned fleet + hit Ace (0x%p, pause=%d, hp=%.1f, dying=%u, dead=%d)",
                    aceShip, MpHooks::GetCurrentPauseMode(), ReadCarcassHpSEH(aceShip),
                    ReadCarcassDyingSEH(aceShip), IsCarcassAliveSEH(aceShip) ? 0 : 1);
        g_stage = Stage::Stage2WaitPodAndTestGrace;
        g_stageAtMs = now;
        break;
    }

    case Stage::Stage2WaitPodAndTestGrace: {
        void* containerPtr = nullptr;
        uint32_t podId = 0;
        {
            std::lock_guard<std::mutex> lock(g_podMutex);
            for (auto& pod : g_pods) {
                if (EqualsIgnoreCaseStr(pod.pilotId, "Ace")) {
                    if (!pod.containerPtr && pod.modulePtr) {
                        pod.containerPtr = FindContainerForRescuePodSEH(pod.modulePtr);
                    }
                    containerPtr = pod.containerPtr;
                    podId = pod.podNetId;
                    break;
                }
            }
        }
        if (!containerPtr) {
            if (now - g_stageAtMs > 10000u) {
                Fail("Stage 2 timed out waiting for Ace RescuePod container");
            }
            return;
        }
        g_acePodNetId = podId;

        // 2a. Verify fighter death did NOT mark Ace dead in profile
        bool found = false, dead = true;
        const std::wstring profilePath = GetPermadeathProfilePath();
        if (!CheckProfilePilotDead(profilePath.c_str(), "Ace", found, dead) || !found || dead) {
            Fail("Stage 2 FAILED: Ace marked dead merely from fighter destruction!");
            return;
        }

        // 2b. Apply massive damage DURING grace period and assert pod survives completely!
        const float hpBefore = ReadCarcassHpSEH(containerPtr);
        const bool aliveBefore = IsCarcassAliveSEH(containerPtr) && (ReadCarcassDyingSEH(containerPtr) == 0u);
        ApplyNativeCarcassDamageSEH(kAddrCarcassApplyDamage, containerPtr, 99999.0f);
        const float hpAfter = ReadCarcassHpSEH(containerPtr);
        const bool aliveAfter = IsCarcassAliveSEH(containerPtr) && (ReadCarcassDyingSEH(containerPtr) == 0u);
        MP_LOG_INFO("[SPIKE2-E2E] Stage 2 grace damage check: hp %.1f -> %.1f, alive %d -> %d",
                    hpBefore, hpAfter, aliveBefore ? 1 : 0, aliveAfter ? 1 : 0);
        if (!aliveBefore || !aliveAfter || hpAfter < hpBefore) {
            Fail("Stage 2 FAILED: Ace RescuePod was killed during grace period!");
            return;
        }
        if (!CheckProfilePilotDead(profilePath.c_str(), "Ace", found, dead) || !found || dead) {
            Fail("Stage 2 FAILED: Ace marked dead during grace-period damage!");
            return;
        }

        // 2c. Move Partner Mothership next to Ace's pod to test partner pickup!
        void* partnerMs = FindPartnerMothershipSEH();
        float podPos[3] = {};
        if (!partnerMs || !ReadCarcassPositionSEH(containerPtr, podPos)) {
            Fail("Stage 2 FAILED: Partner Mothership or Ace pod position missing");
            return;
        }
        podPos[0] += 15.0f;
        SetCarcassPositionSEH(partnerMs, podPos);
        MP_LOG_INFO("[SPIKE2-E2E] Stage 2 PASS (grace blocked lethal dmg). Moving Partner Base near Ace Pod #%u",
                    g_acePodNetId);
        g_stage = Stage::Stage3PartnerPickup;
        g_stageAtMs = now;
        break;
    }

    case Stage::Stage3PartnerPickup: {
        bool pickedUp = false;
        bool destroyed = true;
        uint32_t collector = 0;
        {
            std::lock_guard<std::mutex> lock(g_podMutex);
            const int idx = FindTrackedIndexByNetIdLocked(g_acePodNetId);
            if (idx >= 0) {
                pickedUp = g_pods[static_cast<size_t>(idx)].pickedUp;
                destroyed = g_pods[static_cast<size_t>(idx)].destroyed;
                collector = g_pods[static_cast<size_t>(idx)].collectorNetId;
            }
        }
        if (!pickedUp) {
            if (now - g_stageAtMs > 4000u) {
                Fail("Stage 3 timed out waiting for Partner Mothership pickup");
            }
            return;
        }
        if (destroyed || collector != 2001u) {
            Fail("Stage 3 FAILED: Ace pod destroyed or wrong collectorNetId");
            return;
        }

        bool found = false, dead = true;
        const std::wstring profilePath = GetPermadeathProfilePath();
        if (!CheckProfilePilotDead(profilePath.c_str(), "Ace", found, dead) || !found || dead) {
            Fail("Stage 3 FAILED: Ace marked dead after Partner rescue!");
            return;
        }

        // Move Partner Base far away so it cannot touch Corsair's pod
        void* partnerMs = FindPartnerMothershipSEH();
        if (partnerMs) {
            const float farPos[3] = { -1500.0f, 0.0f, 0.0f };
            SetCarcassPositionSEH(partnerMs, farPos);
        }

        // Kill Corsair's fighter to test real combat pod destruction after grace expiry
        void* corsairShip = FindShipByPilotIdSEH("Corsair");
        if (!corsairShip) {
            Fail("Stage 3 could not find Corsair fighter");
            return;
        }
        ApplyNativeCarcassDamageSEH(kAddrShipApplyDamage, corsairShip, 99999.0f, 3u);
        MP_LOG_INFO("[SPIKE2-E2E] Stage 3 PASS (Ace rescued by Partner #2001). Hit Corsair (0x%p, hp=%.1f, dying=%u)",
                    corsairShip, ReadCarcassHpSEH(corsairShip), ReadCarcassDyingSEH(corsairShip));
        g_corsairDamageSent = false;
        g_stage = Stage::Stage4KillCorsairAndDestroyPod;
        g_stageAtMs = now;
        break;
    }

    case Stage::Stage4KillCorsairAndDestroyPod: {
        void* containerPtr = nullptr;
        ULONGLONG spawnMs = 0;
        bool destroyed = false;
        uint32_t podId = 0;
        {
            std::lock_guard<std::mutex> lock(g_podMutex);
            for (auto& pod : g_pods) {
                if (EqualsIgnoreCaseStr(pod.pilotId, "Corsair")) {
                    if (!pod.containerPtr && pod.modulePtr) {
                        pod.containerPtr = FindContainerForRescuePodSEH(pod.modulePtr);
                    }
                    containerPtr = pod.containerPtr;
                    spawnMs = pod.spawnTimeMs;
                    destroyed = pod.destroyed;
                    podId = pod.podNetId;
                    break;
                }
            }
        }

        if (!destroyed) {
            if (!containerPtr) {
                if (now - g_stageAtMs > 10000u) {
                    Fail("Stage 4 timed out waiting for Corsair RescuePod");
                }
                return;
            }
            g_corsairPodNetId = podId;

            if (!g_corsairDamageSent) {
                const uint32_t graceMs = GetGracePeriodMs();
                if (now - spawnMs < static_cast<ULONGLONG>(graceMs) + 350ull) {
                    return; // Wait until grace expires
                }
                // Before pod destruction, Corsair MUST still be alive in profile!
                bool found = false, dead = true;
                const std::wstring profilePath = GetPermadeathProfilePath();
                if (!CheckProfilePilotDead(profilePath.c_str(), "Corsair", found, dead) || !found || dead) {
                    Fail("Stage 4 FAILED: Corsair marked dead BEFORE RescuePod destruction!");
                    return;
                }

                ApplyNativeCarcassDamageSEH(kAddrCarcassApplyDamage, containerPtr, 99999.0f);
                g_corsairDamageSent = true;
                g_stageAtMs = now;
                return;
            }

            if (now - g_stageAtMs > 4000u) {
                Fail("Stage 4 timed out waiting for RescuePodOnDestruction hook");
            }
            return;
        }

        // Verify immediate permadeath save on disk: Ace dead=0, Corsair dead=1
        const std::wstring profilePath = GetPermadeathProfilePath();
        bool aceFound = false, aceDead = true;
        bool corFound = false, corDead = false;
        if (!CheckProfilePilotDead(profilePath.c_str(), "Ace", aceFound, aceDead) || !aceFound || aceDead) {
            Fail("Stage 4 FAILED: Ace expected alive (dead=0) in final profile!");
            return;
        }
        if (!CheckProfilePilotDead(profilePath.c_str(), "Corsair", corFound, corDead) || !corFound || !corDead) {
            Fail("Stage 4 FAILED: Corsair expected dead (dead=1) in final profile immediately on pod destruction!");
            return;
        }

        MP_LOG_INFO("[SPIKE2-E2E] VERIFIED: graceBlocked=1 partnerPickup=1 (Ace dead=0) podPermadeath=1 (Corsair dead=1)");
        MP_LOG_INFO("[SPIKE2-E2E] RESULT: PASS");
        g_stage = Stage::Done;
        ExitProcess(0);
    }

    case Stage::Done:
    case Stage::Inactive:
    default:
        break;
    }
}

} // namespace Spike2Test

} // namespace

bool Install() {
    if (g_installed) return true;
    g_gracePeriodMs.store(ReadGraceEnvOrDefault(), std::memory_order_release);

    auto createAndEnable = [](uintptr_t addr, void* detour, void** orig, const char* name) -> bool {
        const MH_STATUS s1 = MH_CreateHook(reinterpret_cast<void*>(addr), detour, orig);
        if (s1 != MH_OK) {
            MP_LOG_ERROR("[POD] MH_CreateHook(%s @ 0x%08X) failed (%d)", name, static_cast<uint32_t>(addr), static_cast<int>(s1));
            return false;
        }
        const MH_STATUS s2 = MH_EnableHook(reinterpret_cast<void*>(addr));
        if (s2 != MH_OK) {
            MP_LOG_ERROR("[POD] MH_EnableHook(%s @ 0x%08X) failed (%d)", name, static_cast<uint32_t>(addr), static_cast<int>(s2));
            return false;
        }
        return true;
    };

    bool ok = true;
    ok &= createAndEnable(kAddrRescuePodSetPilot,
                          reinterpret_cast<void*>(&Hook_RescuePodSetPilot),
                          reinterpret_cast<void**>(&g_origSetPilot),
                          "IRescuePod::SetPilot");
    ok &= createAndEnable(kAddrInventoryAddRescuePod,
                          reinterpret_cast<void*>(&Hook_InventoryAddRescuePod),
                          reinterpret_cast<void**>(&g_origAddRescuePod),
                          "Inventory::AddRescuePod");
    ok &= createAndEnable(kAddrRescuePodOnDestruction,
                          reinterpret_cast<void*>(&Hook_RescuePodOnDestruction),
                          reinterpret_cast<void**>(&g_origOnDestruction),
                          "RescuePodModule::OnDestruction");
    g_installed = ok;
    if (ok) {
        MP_LOG_INFO("[POD] EscapePodHooks installed (grace=%u ms)", g_gracePeriodMs.load(std::memory_order_acquire));
    }
    return ok;
}

void Shutdown() {
    if (!g_installed) return;
    MH_DisableHook(reinterpret_cast<void*>(kAddrRescuePodOnDestruction));
    MH_DisableHook(reinterpret_cast<void*>(kAddrInventoryAddRescuePod));
    MH_DisableHook(reinterpret_cast<void*>(kAddrRescuePodSetPilot));
    g_installed = false;
    ResetState();
}

void ResetState() {
    std::lock_guard<std::mutex> lock(g_podMutex);
    g_pods.clear();
    g_nextPodNetId = 1u;
}

bool ShouldBlockCarcassDamage(void* carcass, float dmg) {
    void* modPtr = nullptr;
    if (!ReadRescuePodFromContainerSEH(carcass, modPtr) || !modPtr) {
        return false;
    }

    const ULONGLONG now = GetTickCount64();
    const uint32_t graceMs = g_gracePeriodMs.load(std::memory_order_acquire);
    uint32_t podNetId = 0;
    std::string pilotId;
    bool logBlock = false;
    ULONGLONG elapsed = 0;

    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        const int idx = FindTrackedIndexByModuleLocked(modPtr);
        if (idx < 0) {
            return false; // Enemy/untracked pod: vanilla behavior
        }
        auto& pod = g_pods[static_cast<size_t>(idx)];
        if (!pod.containerPtr) pod.containerPtr = carcass;
        if (pod.pickedUp || pod.destroyed) return true;
        if (pod.isClientProxy) return true; // Client relies on Host for pod damage/destruction

        elapsed = now - pod.spawnTimeMs;
        if (elapsed < graceMs) {
            if (!pod.loggedGraceBlock) {
                pod.loggedGraceBlock = true;
                logBlock = true;
                podNetId = pod.podNetId;
                pilotId = pod.pilotId;
            }
            // Also block outside mutex after logging
        } else {
            const float curHp = ReadCarcassHpSEH(carcass);
            if (dmg > 0.0f && (curHp - dmg) <= 0.0f) {
                pod.combatKilled = true;
            }
            return false;
        }
    }

    if (logBlock) {
        MP_LOG_INFO("[POD] Blocked %.1f damage to RescuePod #%u ('%s') during grace window (%llu/%u ms)",
                    dmg, podNetId, pilotId.c_str(), static_cast<unsigned long long>(elapsed), graceMs);
    }
    return true;
}

bool IsRescuePodModule(const void* modulePtr) {
    if (!modulePtr) return false;
    __try {
        return *reinterpret_cast<const uint32_t*>(modulePtr) == kVtblRescuePodModule;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsSpawningClientProxy() {
    return g_spawningClientProxy.load(std::memory_order_acquire);
}

void SetGracePeriodMs(uint32_t graceMs) {
    g_gracePeriodMs.store(graceMs, std::memory_order_release);
}

uint32_t GetGracePeriodMs() {
    return g_gracePeriodMs.load(std::memory_order_acquire);
}

void SetPermadeathProfilePath(const std::wstring& path) {
    std::lock_guard<std::mutex> lock(g_pathMutex);
    g_customProfilePath = path;
}

std::wstring GetPermadeathProfilePath() {
    return ResolveActiveProfilePath();
}

void SetPermadeathCallback(PermadeathCallback cb) {
    g_permadeathCallback.store(cb, std::memory_order_release);
}

void Tick() {
    // 1. Resolve ModuleContainer* and announce Host spawns over network
    struct NetAnnounce {
        uint32_t podNetId;
        uint8_t ownerTeam;
        float pos[3];
        std::string pilotId;
    };
    std::vector<NetAnnounce> toAnnounce;
    std::vector<size_t> toPickupByPartner;

    void* partnerMs = FindPartnerMothershipSEH();
    float partnerPos[3] = {};
    const bool hasPartnerPos = partnerMs && ReadCarcassPositionSEH(partnerMs, partnerPos);

    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        for (size_t i = 0; i < g_pods.size(); ++i) {
            auto& pod = g_pods[i];
            if (pod.pickedUp || pod.destroyed) continue;
            if (!pod.containerPtr && pod.modulePtr) {
                pod.containerPtr = FindContainerForRescuePodSEH(pod.modulePtr);
            }
            if (!pod.containerPtr) continue;

            float podPos[3] = {};
            const bool hasPos = ReadCarcassPositionSEH(pod.containerPtr, podPos);
            if (hasPos && !pod.isClientProxy && !pod.announcedToNet && MpSession::IsHostSyncActive()) {
                pod.announcedToNet = true;
                toAnnounce.push_back({ pod.podNetId, pod.ownerTeam, { podPos[0], podPos[1], podPos[2] }, pod.pilotId });
            }

            if (hasPos && hasPartnerPos && !pod.isClientProxy) {
                const float dx = podPos[0] - partnerPos[0];
                const float dy = podPos[1] - partnerPos[1];
                const float dz = podPos[2] - partnerPos[2];
                const float distSq = dx * dx + dy * dy + dz * dz;
                if (distSq <= kPartnerPickupRadius * kPartnerPickupRadius) {
                    toPickupByPartner.push_back(i);
                }
            }
        }
    }

    for (const auto& a : toAnnounce) {
        MpSession::OnHostRescuePodSpawned(a.podNetId, a.ownerTeam, a.pos, a.pilotId.c_str());
    }
    for (size_t idx : toPickupByPartner) {
        RescuePodByCollector(idx, 2001u);
    }

    // 2. Drive automated Spike 2 E2E test when SW_MP_SPIKE2_TEST=1
    Spike2Test::Tick();
}

void SpawnClientProxyPod(uint32_t podNetId, uint8_t ownerTeam, const char* pilotId, const float pos[3]) {
    if (!pos || !pilotId) return;
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        if (FindTrackedIndexByNetIdLocked(podNetId) >= 0) return;
    }

    g_spawningClientProxy.store(true, std::memory_order_release);
    void* container = SpawnSyncedPodContainerSEH(pos);
    g_spawningClientProxy.store(false, std::memory_order_release);
    if (!container) return;

    void* modPtr = nullptr;
    ReadRescuePodFromContainerSEH(container, modPtr);

    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        TrackedRescuePod pod{};
        pod.podNetId = podNetId;
        pod.modulePtr = modPtr;
        pod.containerPtr = container;
        pod.pilotId = pilotId;
        pod.ownerTeam = ownerTeam;
        pod.ownerSide = (ownerTeam == 1u) ? "Player" : "MP_Ally_Team";
        pod.spawnTimeMs = GetTickCount64();
        pod.isClientProxy = true;
        g_pods.push_back(std::move(pod));
    }
    MP_LOG_INFO("[POD] Client spawned proxy RescuePod #%u for pilot '%s'", podNetId, pilotId);
}

void HandleHostRemotePickup(uint32_t podNetId, uint32_t collectorNetId) {
    size_t idx = 0;
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        const int found = FindTrackedIndexByNetIdLocked(podNetId);
        if (found < 0) return;
        idx = static_cast<size_t>(found);
    }
    RescuePodByCollector(idx, collectorNetId);
}

void OnClientRemotePodPickedUp(uint32_t podNetId, uint32_t collectorNetId, const char* pilotId) {
    void* modulePtr = nullptr;
    void* containerPtr = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        const int found = FindTrackedIndexByNetIdLocked(podNetId);
        if (found >= 0) {
            auto& pod = g_pods[static_cast<size_t>(found)];
            if (pod.pickedUp) return;
            pod.pickedUp = true;
            pod.collectorNetId = collectorNetId;
            modulePtr = pod.modulePtr;
            containerPtr = pod.containerPtr;
        }
    }

    g_suppressPodDestruction.store(true, std::memory_order_release);
    if (!containerPtr && modulePtr) {
        containerPtr = FindContainerForRescuePodSEH(modulePtr);
    }
    if (containerPtr) {
        KillContainerQuietlySEH(containerPtr);
    } else if (modulePtr) {
        DestroyModuleObjectSEH(modulePtr);
    }
    g_suppressPodDestruction.store(false, std::memory_order_release);

    MP_LOG_INFO("[POD] Synced RescuePod #%u ('%s') picked up by Mothership #%u",
                podNetId, pilotId ? pilotId : "", collectorNetId);
}

void OnClientRemotePodDestroyed(uint32_t podNetId, const char* pilotId) {
    void* modulePtr = nullptr;
    void* containerPtr = nullptr;
    uint8_t ownerTeam = 2u;
    std::string pid = pilotId ? pilotId : "";
    {
        std::lock_guard<std::mutex> lock(g_podMutex);
        const int found = FindTrackedIndexByNetIdLocked(podNetId);
        if (found >= 0) {
            auto& pod = g_pods[static_cast<size_t>(found)];
            if (pod.destroyed || pod.pickedUp) return;
            pod.destroyed = true;
            modulePtr = pod.modulePtr;
            containerPtr = pod.containerPtr;
            ownerTeam = pod.ownerTeam;
            if (pid.empty()) pid = pod.pilotId;
        }
    }

    g_suppressPodDestruction.store(true, std::memory_order_release);
    if (!containerPtr && modulePtr) {
        containerPtr = FindContainerForRescuePodSEH(modulePtr);
    }
    if (containerPtr) {
        KillContainerQuietlySEH(containerPtr);
    } else if (modulePtr) {
        DestroyModuleObjectSEH(modulePtr);
    }
    g_suppressPodDestruction.store(false, std::memory_order_release);

    MP_LOG_INFO("[POD] Synced PERMADEATH: RescuePod #%u ('%s') destroyed on Host", podNetId, pid.c_str());
    PersistPilotPermadeath(pid);
    if (auto cb = g_permadeathCallback.load(std::memory_order_acquire)) {
        cb(ownerTeam, pid.c_str());
    }
}

std::vector<DriftingPodInfo> GetActiveDriftingPods() {
    std::vector<DriftingPodInfo> out;
    std::lock_guard<std::mutex> lock(g_podMutex);
    for (const auto& pod : g_pods) {
        if (!pod.pickedUp && !pod.destroyed && !pod.isClientProxy && !pod.pilotId.empty()) {
            out.push_back(DriftingPodInfo{ pod.ownerTeam, pod.pilotId });
        }
    }
    return out;
}

} // namespace swmp::EscapePodHooks
