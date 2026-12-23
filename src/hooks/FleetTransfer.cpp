#include "FleetTransfer.h"
#include "MpHooks.h"
#include "../core/Logger.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace swmp::FleetTransfer {

namespace {

// Verified StarWolves.exe (TS=0x430EFB16, SizeOfImage=0x00312000) addresses
constexpr uintptr_t kAddrGlobalRoot               = 0x006DA200;
constexpr uintptr_t kAddrStrCstr                  = 0x00451880; // const char* __thiscall EngineString::c_str()
constexpr uintptr_t kAddrStrCtor                  = 0x00451890; // void* __thiscall EngineString::ctor(const char*)
constexpr uintptr_t kAddrStrDtor                  = 0x00451770; // void __thiscall EngineString::dtor()
constexpr uintptr_t kAddrEngineStr36Ctor          = 0x0040A5C0; // void* __thiscall EngineString36::ctor(const char*)
constexpr uintptr_t kAddrEngineStr36Dtor          = 0x004035A0; // void __thiscall EngineString36::dtor()

constexpr uintptr_t kAddrTeamMgrGetPlayerTeam     = 0x00556E10; // void* __thiscall TeamManager::GetPlayerTeam()
constexpr uintptr_t kAddrPlayerTeamGetMotherShip  = 0x00548FE0; // void* __thiscall PlayerTeam::GetMotherShip()

constexpr uintptr_t kAddrShipPushCmd              = 0x005A4AA0; // RTTI / cmd-queue vtable[+0x10] tag for ShipCarcass
constexpr uintptr_t kAddrShipGetPilot             = 0x005A1410; // void* __thiscall Ship::GetPilot()
constexpr uintptr_t kAddrHangarGetShip            = 0x00599670; // void* __thiscall BigShipHangar::GetShip(int32_t slot)

constexpr uintptr_t kAddrPilotGetSideName         = 0x004E60E0; // const void* __thiscall Pilot::GetSideName() -> EngineString*
constexpr uintptr_t kAddrPilotGetPerks            = 0x004E5A10; // void* __thiscall Pilot::GetPerks()
constexpr uintptr_t kAddrPilotAddExperience       = 0x004E5900; // void __thiscall Pilot::AddExperience(float)
constexpr uintptr_t kAddrPilotLearnPerk           = 0x004E7650; // int __thiscall Pilot::LearnPerk(const EngineString36*)
constexpr uintptr_t kAddrPilotUnlearnPerk         = 0x004E7760; // int __thiscall Pilot::UnlearnPerk(const EngineString36*, int32_t refundOverride)
constexpr uintptr_t kAddrPilotPerksHavePerk       = 0x004EC0C0; // int __thiscall PilotPerks::HavePerk(const EngineString*)
constexpr uintptr_t kAddrPilotPerksAcquirePerk    = 0x004EC4A0; // int __thiscall PilotPerks::AcquirePerk(const EngineString*)

constexpr uintptr_t kAddrStartLevel               = 0x00490090; // void __thiscall WorldManager::StartLevel(const char*, int)
constexpr uintptr_t kAddrSetState                 = 0x004B5C00; // int __thiscall GameStateMachine::SetState(int)
constexpr uintptr_t kAddrLuaState                 = 0x006D9AD4;

constexpr uintptr_t kAddrGetSpecialActionDefMgr   = 0x0048F600; // void* __cdecl GetSpecialActionDefManager()
constexpr uintptr_t kAddrSpecMgrFindByType        = 0x005C1B20; // void* __thiscall SpecialActionManager::FindByType(uint32_t type)
constexpr uintptr_t kAddrSpecMgrAddAction         = 0x005C28E0; // int __thiscall SpecialActionManager::AddAction(void* def)

constexpr uintptr_t kAddrListSeek                 = 0x0053D440; // void __thiscall EngineList::Seek(int32_t idx)
constexpr uintptr_t kAddrModuleSlotGetModule      = 0x004F0FC0; // void* __thiscall ModuleSlot::GetModule()
constexpr uintptr_t kAddrGetModuleFactory         = 0x0048F380; // void* __cdecl GetModuleFactory()
constexpr uintptr_t kAddrCreateModule             = 0x0058DE90; // void* __thiscall ModuleFactory::CreateModule(const char*)
constexpr uintptr_t kAddrShipMountModule          = 0x005A58C0; // int __thiscall Ship::MountModule(void* mod, int, int)
constexpr uintptr_t kAddrShipUnmountModule        = 0x005A4040; // int __thiscall Ship::UnmountModule(void* mod)

constexpr uintptr_t kAddrInventoryAddModule       = 0x0059D290; // int __thiscall Inventory::AddModule(const char* name, int32_t count)
constexpr uintptr_t kAddrInventoryAddShip         = 0x0059DB20; // int __thiscall Inventory::AddShip(const char* hullName, int32_t count)

constexpr size_t kPerkNodeStride = 0x4EC;

struct EngineString {
    uint32_t handle;
};

using FnStrCstr                = const char* (__thiscall*)(const void*);
using FnStrCtor                = void*       (__thiscall*)(void*, const char*);
using FnStrDtor                = void        (__thiscall*)(void*);
using FnTeamMgrGetPlayerTeam   = void*       (__thiscall*)(void*);
using FnPlayerTeamGetMS        = void*       (__thiscall*)(void*);
using FnShipGetPilot           = void*       (__thiscall*)(void*);
using FnHangarGetShip          = void*       (__thiscall*)(void*, int32_t);
using FnPilotGetSideName       = const void* (__thiscall*)(void*);
using FnPilotAddExperience     = void        (__thiscall*)(void*, float);
using FnPilotLearnPerk         = int         (__thiscall*)(void*, const void*);
using FnPilotUnlearnPerk       = int         (__thiscall*)(void*, const void*, int32_t);
using FnStartLevel             = void        (__thiscall*)(void*, const char*, int32_t);
using FnSetState               = int         (__thiscall*)(void*, int32_t);
using FnPilotPerksHavePerk     = int         (__thiscall*)(void*, const void*);
using FnPilotPerksAcquirePerk  = int         (__thiscall*)(void*, const void*);
using FnGetSpecDefMgr          = void*       (__cdecl*)();
using FnSpecMgrFindByType      = void*       (__thiscall*)(void*, uint32_t);
using FnSpecMgrAddAction       = int         (__thiscall*)(void*, void*);
using FnListSeek               = void        (__thiscall*)(void*, int32_t);
using FnModuleSlotGetModule    = void*       (__thiscall*)(void*);
using FnGetModuleFactory       = void*       (__cdecl*)();
using FnCreateModule           = void*       (__thiscall*)(void*, const char*);
using FnShipMountModule        = int         (__thiscall*)(void*, void*, int32_t, int32_t);
using FnShipUnmountModule      = int         (__thiscall*)(void*, void*);
using FnInventoryAdd           = int         (__thiscall*)(void*, const char*, int32_t);
using FnXmlObjIsType           = int         (__thiscall*)(void*, uint32_t);
using FnSpecDefGetType         = uint32_t    (__thiscall*)(void*);
using FnSpecDefGetLevel        = int32_t     (__thiscall*)(void*);
using FnSpecDefGetName         = const void* (__thiscall*)(void*);

struct LivePilotSlot {
    void* pilot = nullptr;
    void* ship = nullptr;
    bool isMothership = false;
    bool docked = false;
};

struct RawInventorySlotInfo {
    char name[128] = {};
    int32_t rawCount = 0;
    int32_t packSize = 1;
    bool isShip = false;
    bool isRocket = false;
};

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

bool ResolvePlayerTeamAndMotherShipSEH(void** outPlayerTeam, void** outMotherShip) {
    if (outPlayerTeam) *outPlayerTeam = nullptr;
    if (outMotherShip) *outMotherShip = nullptr;
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return false;
        void* teamMgr = *reinterpret_cast<void* const*>(root + 0x4C);
        if (!teamMgr) return false;
        void* playerTeam = reinterpret_cast<FnTeamMgrGetPlayerTeam>(kAddrTeamMgrGetPlayerTeam)(teamMgr);
        if (!playerTeam) return false;
        void* mothership = reinterpret_cast<FnPlayerTeamGetMS>(kAddrPlayerTeamGetMotherShip)(playerTeam);
        if (outPlayerTeam) *outPlayerTeam = playerTeam;
        if (outMotherShip) *outMotherShip = mothership;
        return mothership != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadTeamCreditsSEH(void* playerTeam, int32_t& outCredits) {
    outCredits = 0;
    if (!playerTeam) return false;
    __try {
        outCredits = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(playerTeam) + 0x10C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteTeamCreditsSEH(void* playerTeam, int32_t credits) {
    if (!playerTeam) return false;
    __try {
        *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(playerTeam) + 0x10C) = credits;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsShipCarcassSEH(void* ptr) {
    if (!ptr) return false;
    __try {
        const auto* base = reinterpret_cast<const uint8_t*>(ptr);
        const uintptr_t cmdQvtbl = *reinterpret_cast<const uintptr_t*>(base + 0x4C0);
        if (!cmdQvtbl) return false;
        return *reinterpret_cast<const uintptr_t*>(cmdQvtbl + 0x10) == kAddrShipPushCmd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsDeadCarcassSEH(void* carcass) {
    if (!carcass) return true;
    __try {
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcass) + 0x20) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool IsDockedCarcassSEH(void* carcass) {
    if (!carcass) return false;
    __try {
        return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(carcass) + 0x838) == 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::mutex g_runtimeHullMutex;
std::unordered_map<std::string, std::string> g_runtimeHullByTag;

std::string ToLowerKey(const char* s) {
    std::string out;
    if (!s) return out;
    out.reserve(std::strlen(s));
    for (; *s; ++s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    }
    return out;
}

bool LookupRuntimeHullTemplate(const char* runtimeName, char* dst, size_t dstCap) {
    if (!runtimeName || !runtimeName[0] || !dst || dstCap == 0) return false;
    const std::string key = ToLowerKey(runtimeName);
    std::lock_guard<std::mutex> lock(g_runtimeHullMutex);
    auto it = g_runtimeHullByTag.find(key);
    if (it == g_runtimeHullByTag.end() || it->second.empty()) return false;
    CopySafeCstr(it->second.c_str(), dst, dstCap);
    return dst[0] != '\0';
}

bool MapFlatImageToXmlHull(const char* flatImg, char* dst, size_t dstCap) {
    if (!flatImg || !flatImg[0] || !dst || dstCap == 0) return false;
    struct ExactMap { const char* icon; const char* hull; };
    static constexpr ExactMap kExact[] = {
        { "mothership_icon",  "Mothership" },
        { "wyvern_icon",      "Wyvern_pl0" },
        { "yacht_icon",       "Yacht_pl0" },
        { "butcher",          "Butcher_pl0" },
        { "MP_Mship_Heretic", "Mothership_heretic" },
        { "MP_Mship_Tri",     "Mothership_tri" },
        { "MP_Mship_Pir",     "Mothership_pir" },
        { "MP_Mship_Pat",     "Mothership_pat" },
        { "MP_Mship_Nav",     "Mothership_nav" },
        { "MP_Mship_Ino",     "Mothership_ino" },
        { "MP_Mship_Uss",     "Mothership_uss" },
        { "MP_Mship_Lan",     "Mothership_lan" },
    };
    for (const auto& e : kExact) {
        if (EqualsIgnoreCase(flatImg, e.icon)) {
            CopySafeCstr(e.hull, dst, dstCap);
            return true;
        }
    }
    struct SuffixMap { const char* iconSuffix; const char* hullSuffix; };
    static constexpr SuffixMap kSuffixes[] = {
        { "_player",   "_pl0" },
        { "_pirate",   "_pir0" },
        { "_patrol",   "_pat0" },
        { "_uss",      "_uss0" },
        { "_triada",   "_tri0" },
        { "_inoco",    "_ino0" },
        { "_military", "_nav0" },
    };
    const size_t len = std::strlen(flatImg);
    for (const auto& s : kSuffixes) {
        const size_t sufLen = std::strlen(s.iconSuffix);
        if (len > sufLen && EqualsIgnoreCase(flatImg + (len - sufLen), s.iconSuffix)) {
            std::string mapped(flatImg, len - sufLen);
            mapped += s.hullSuffix;
            CopySafeCstr(mapped.c_str(), dst, dstCap);
            return true;
        }
    }
    return false;
}

void ReadShipHullTemplateSEH(void* ship, char* dst, size_t dstCap) {
    if (!dst || dstCap == 0) return;
    dst[0] = '\0';
    if (!ship) return;
    ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(ship) + 0x9C, dst, dstCap);
    if (dst[0] == '\0' || std::strncmp(dst, "MP_", 3) == 0) {
        char mapped[128] = {};
        if (dst[0] != '\0' && LookupRuntimeHullTemplate(dst, mapped, sizeof(mapped))) {
            CopySafeCstr(mapped, dst, dstCap);
            return;
        }
        char flatBuf[128] = {};
        __try {
            const auto* bytes = reinterpret_cast<const uint8_t*>(ship);
            const char* flatImg = *reinterpret_cast<const char* const*>(bytes + 0x37C);
            if (flatImg && flatImg[0] != '\0') {
                CopySafeCstr(flatImg, flatBuf, sizeof(flatBuf));
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            flatBuf[0] = '\0';
        }
        if (flatBuf[0] != '\0' && MapFlatImageToXmlHull(flatBuf, mapped, sizeof(mapped))) {
            CopySafeCstr(mapped, dst, dstCap);
        }
    }
}

void* ShipGetPilotSEH(void* ship) {
    if (!ship) return nullptr;
    __try {
        return reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot)(ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool IsPilotSideNamedSEH(void* pilot, const char* targetSide) {
    if (!pilot || !targetSide || targetSide[0] == '\0') return false;
    char sideBuf[64] = {};
    __try {
        const void* sideStr = reinterpret_cast<FnPilotGetSideName>(kAddrPilotGetSideName)(pilot);
        if (!sideStr) return false;
        const char* cstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(sideStr);
        if (!cstr) return false;
        CopySafeCstr(cstr, sideBuf, sizeof(sideBuf));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return EqualsIgnoreCase(sideBuf, targetSide);
}

bool IsPilotSidePlayerSEH(void* pilot) {
    return IsPilotSideNamedSEH(pilot, "Player");
}

int CollectLivePilotsForSideSEH(const char* sideName, void* mothership, LivePilotSlot* outSlots, int maxSlots) {
    if (!sideName || !outSlots || maxSlots <= 0) return 0;
    int count = 0;

    auto addUnique = [&](void* pilot, void* ship, bool isMs, bool docked) {
        if (!pilot || count >= maxSlots) return;
        for (int i = 0; i < count; ++i) {
            if (outSlots[i].pilot == pilot) return;
        }
        outSlots[count++] = LivePilotSlot{pilot, ship, isMs, docked};
    };

    if (mothership) {
        addUnique(ShipGetPilotSEH(mothership), mothership, true, false);
        __try {
            void* hangar = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(mothership) + 0xF5C);
            if (hangar) {
                auto fnGetShip = reinterpret_cast<FnHangarGetShip>(kAddrHangarGetShip);
                for (int32_t s = 0; s < 16; ++s) {
                    void* ship = fnGetShip(hangar, s);
                    if (!ship || IsDeadCarcassSEH(ship) || !IsShipCarcassSEH(ship)) continue;
                    addUnique(ShipGetPilotSEH(ship), ship, false, true);
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        const uintptr_t sceneMgr = root ? *reinterpret_cast<const uintptr_t*>(root + 0x18) : 0u;
        const uintptr_t head = sceneMgr ? *reinterpret_cast<const uintptr_t*>(sceneMgr + 0x24) : 0u;
        uintptr_t node = head ? *reinterpret_cast<const uintptr_t*>(head + 0x08) : 0u;
        for (int guard = 0; node && guard < 4096; ++guard) {
            const uintptr_t itemPtr = *reinterpret_cast<const uintptr_t*>(node + 0x00);
            const uintptr_t nextNode = *reinterpret_cast<const uintptr_t*>(node + 0x08);
            if (itemPtr) {
                void* carcass = reinterpret_cast<void*>(itemPtr - 8u);
                if (carcass != mothership && !IsDeadCarcassSEH(carcass) && IsShipCarcassSEH(carcass)) {
                    void* pilot = ShipGetPilotSEH(carcass);
                    if (pilot && IsPilotSideNamedSEH(pilot, sideName)) {
                        addUnique(pilot, carcass, false, IsDockedCarcassSEH(carcass));
                    }
                }
            }
            node = nextNode;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }

    return count;
}

int CollectLivePilotsSEH(void* mothership, LivePilotSlot* outSlots, int maxSlots) {
    if (!mothership || !outSlots || maxSlots <= 0) return 0;
    int count = 0;

    auto addUnique = [&](void* pilot, void* ship, bool isMs, bool docked) {
        if (!pilot || count >= maxSlots) return;
        for (int i = 0; i < count; ++i) {
            if (outSlots[i].pilot == pilot) return;
        }
        outSlots[count++] = LivePilotSlot{pilot, ship, isMs, docked};
    };

    // 1. Mothership pilot
    addUnique(ShipGetPilotSEH(mothership), mothership, true, false);

    // 2. Hangar slots inside Mothership
    __try {
        void* hangar = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(mothership) + 0xF5C);
        if (hangar) {
            auto fnGetShip = reinterpret_cast<FnHangarGetShip>(kAddrHangarGetShip);
            for (int32_t s = 0; s < 16; ++s) {
                void* ship = fnGetShip(hangar, s);
                if (!ship || IsDeadCarcassSEH(ship) || !IsShipCarcassSEH(ship)) continue;
                addUnique(ShipGetPilotSEH(ship), ship, false, true);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }

    // 3. Space ships in CarcassList belonging to "Player"
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        const uintptr_t sceneMgr = root ? *reinterpret_cast<const uintptr_t*>(root + 0x18) : 0u;
        const uintptr_t head = sceneMgr ? *reinterpret_cast<const uintptr_t*>(sceneMgr + 0x24) : 0u;
        uintptr_t node = head ? *reinterpret_cast<const uintptr_t*>(head + 0x08) : 0u;
        for (int guard = 0; node && guard < 4096; ++guard) {
            const uintptr_t itemPtr = *reinterpret_cast<const uintptr_t*>(node + 0x00);
            const uintptr_t nextNode = *reinterpret_cast<const uintptr_t*>(node + 0x08);
            if (itemPtr) {
                void* carcass = reinterpret_cast<void*>(itemPtr - 8u);
                if (carcass != mothership && !IsDeadCarcassSEH(carcass) && IsShipCarcassSEH(carcass)) {
                    void* pilot = ShipGetPilotSEH(carcass);
                    if (pilot && IsPilotSidePlayerSEH(pilot)) {
                        addUnique(pilot, carcass, false, IsDockedCarcassSEH(carcass));
                    }
                }
            }
            node = nextNode;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }

    return count;
}

int CollectShipModulesSEH(void* ship, char outNames[][64], int maxOut) {
    if (!ship || !outNames || maxOut <= 0) return 0;
    int total = 0;
    __try {
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);

        void* holdersList = bytes + 0xDE8;
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;

            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            void* slotsList = hBytes + 0x3C;
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;

                void* mod = fnSlotGetMod(slot);
                if (!mod) continue;
                ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(mod) + 0x9C, outNames[total], 64);
                if (outNames[total][0] != '\0') {
                    ++total;
                    if (total >= maxOut) return total;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return total;
}

bool ApplyShipModulesSEH(void* ship, const char* const* modNames, int modCount, uint8_t* outStatus) {
    if (!ship) return false;
    __try {
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        auto fnUnmount = reinterpret_cast<FnShipUnmountModule>(kAddrShipUnmountModule);
        auto fnGetFactory = reinterpret_cast<FnGetModuleFactory>(kAddrGetModuleFactory);
        auto fnCreateMod = reinterpret_cast<FnCreateModule>(kAddrCreateModule);
        auto fnMount = reinterpret_cast<FnShipMountModule>(kAddrShipMountModule);

        void* mountedPtrs[64] = {};
        int mountedCount = 0;

        void* holdersList = bytes + 0xDE8;
        const int32_t holderCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        for (int32_t hi = 0; hi < holderCount; ++hi) {
            fnSeek(holdersList, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;

            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            void* slotsList = hBytes + 0x3C;
            const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            for (int32_t si = 0; si < slotCount; ++si) {
                fnSeek(slotsList, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;

                void* mod = fnSlotGetMod(slot);
                if (mod && mountedCount < 64) {
                    mountedPtrs[mountedCount++] = mod;
                }
            }
        }

        for (int i = 0; i < mountedCount; ++i) {
            fnUnmount(ship, mountedPtrs[i]);
        }

        void* factory = fnGetFactory();
        if (!factory) return false;
        for (int i = 0; i < modCount; ++i) {
            if (!modNames[i] || modNames[i][0] == '\0') continue;
            void* mod = fnCreateMod(factory, modNames[i]);
            if (!mod) {
                if (outStatus && i < 64) outStatus[i] = 1;
            } else {
                const int rc = fnMount(ship, mod, 0, 1);
                if (rc == 0 && outStatus && i < 64) {
                    outStatus[i] = 2;
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadPilotXpAndPassivePerksSEH(void* pilot, float& outXp, char outPerks[][64], int maxPerks, int& outPerkCount) {
    outXp = 0.0f;
    outPerkCount = 0;
    if (!pilot) return false;
    __try {
        const auto* bytes = reinterpret_cast<const uint8_t*>(pilot);
        outXp = *reinterpret_cast<const float*>(bytes + 0x59C);
        void* perks = *reinterpret_cast<void* const*>(bytes + 0x5AC);
        if (perks) {
            const auto* pBytes = reinterpret_cast<const uint8_t*>(perks);
            const uint8_t* nodesBase = *reinterpret_cast<const uint8_t* const*>(pBytes + 0x3C);
            const int32_t nodeCount = std::clamp(*reinterpret_cast<const int32_t*>(pBytes + 0x40), 0, 512);
            if (nodesBase) {
                for (int32_t i = 0; i < nodeCount && outPerkCount < maxPerks; ++i) {
                    const uint8_t* node = nodesBase + static_cast<size_t>(i) * kPerkNodeStride;
                    if (*reinterpret_cast<const uint32_t*>(node + 0x384) != 0u) {
                        ReadEngineStringSEH(node + 0x3C, outPerks[outPerkCount], 64);
                        if (outPerks[outPerkCount][0] != '\0') {
                            ++outPerkCount;
                        }
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CollectPilotActivePerksSEH(void* pilot, char outPerks[][64], int maxPerks, int& outCount) {
    outCount = 0;
    if (!pilot) return false;
    __try {
        void* defMgr = reinterpret_cast<FnGetSpecDefMgr>(kAddrGetSpecialActionDefMgr)();
        if (!defMgr) return true;
        const uintptr_t head = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<const uint8_t*>(defMgr) + 0x08);
        if (!head) return true;

        void* pilotSpecMgr = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;
        auto fnFindByType = reinterpret_cast<FnSpecMgrFindByType>(kAddrSpecMgrFindByType);

        uintptr_t cur = *reinterpret_cast<const uintptr_t*>(head);
        for (int guard = 0; cur && cur != head && guard < 512 && outCount < maxPerks; ++guard) {
            void* def = *reinterpret_cast<void* const*>(cur + 0x08);
            if (def) {
                auto** vtbl = *reinterpret_cast<void***>(def);
                const uint32_t actionType = reinterpret_cast<FnSpecDefGetType>(vtbl[0x14 / 4])(def);
                const int32_t defLevel = reinterpret_cast<FnSpecDefGetLevel>(vtbl[0x20 / 4])(def);
                void* owned = fnFindByType(pilotSpecMgr, actionType);
                if (owned) {
                    auto** ownVtbl = *reinterpret_cast<void***>(owned);
                    const int32_t ownLevel = reinterpret_cast<FnSpecDefGetLevel>(ownVtbl[0x20 / 4])(owned);
                    if (ownLevel >= defLevel) {
                        const void* nameStr36 = reinterpret_cast<FnSpecDefGetName>(vtbl[0x30 / 4])(def);
                        const char* cstr = nameStr36
                            ? *reinterpret_cast<const char* const*>(reinterpret_cast<const uint8_t*>(nameStr36) + 0x1C)
                            : nullptr;
                        if (cstr && cstr[0] != '\0') {
                            CopySafeCstr(cstr, outPerks[outCount], 64);
                            if (outPerks[outCount][0] != '\0') {
                                ++outCount;
                            }
                        }
                    }
                }
            }
            cur = *reinterpret_cast<const uintptr_t*>(cur);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool GrantPassivePerkSEH(void* pilot, const char* perkName) {
    if (!pilot || !perkName || perkName[0] == '\0') return false;
    __try {
        void* perks = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(pilot) + 0x5AC);
        if (!perks) return false;
        EngineString es{0};
        reinterpret_cast<FnStrCtor>(kAddrStrCtor)(&es, perkName);
        int result = 1;
        if (!reinterpret_cast<FnPilotPerksHavePerk>(kAddrPilotPerksHavePerk)(perks, &es)) {
            result = reinterpret_cast<FnPilotPerksAcquirePerk>(kAddrPilotPerksAcquirePerk)(perks, &es);
        }
        reinterpret_cast<FnStrDtor>(kAddrStrDtor)(&es);
        return result != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool GrantActivePerkSEH(void* pilot, const char* perkName) {
    if (!pilot || !perkName || perkName[0] == '\0') return false;
    __try {
        void* defMgr = reinterpret_cast<FnGetSpecDefMgr>(kAddrGetSpecialActionDefMgr)();
        if (!defMgr) return false;
        const uintptr_t head = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<const uint8_t*>(defMgr) + 0x08);
        if (!head) return false;

        void* pilotSpecMgr = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;
        auto fnFindByType = reinterpret_cast<FnSpecMgrFindByType>(kAddrSpecMgrFindByType);
        auto fnAddAction = reinterpret_cast<FnSpecMgrAddAction>(kAddrSpecMgrAddAction);

        uintptr_t cur = *reinterpret_cast<const uintptr_t*>(head);
        for (int guard = 0; cur && cur != head && guard < 512; ++guard) {
            void* def = *reinterpret_cast<void* const*>(cur + 0x08);
            if (def) {
                auto** vtbl = *reinterpret_cast<void***>(def);
                const void* nameStr36 = reinterpret_cast<FnSpecDefGetName>(vtbl[0x30 / 4])(def);
                const char* cstr = nameStr36
                    ? *reinterpret_cast<const char* const*>(reinterpret_cast<const uint8_t*>(nameStr36) + 0x1C)
                    : nullptr;
                if (cstr && EqualsIgnoreCase(cstr, perkName)) {
                    const uint32_t actionType = reinterpret_cast<FnSpecDefGetType>(vtbl[0x14 / 4])(def);
                    const int32_t defLevel = reinterpret_cast<FnSpecDefGetLevel>(vtbl[0x20 / 4])(def);
                    void* owned = fnFindByType(pilotSpecMgr, actionType);
                    bool needGrant = (owned == nullptr);
                    if (owned) {
                        auto** ownVtbl = *reinterpret_cast<void***>(owned);
                        const int32_t ownLevel = reinterpret_cast<FnSpecDefGetLevel>(ownVtbl[0x20 / 4])(owned);
                        needGrant = (ownLevel < defLevel);
                    }
                    if (!needGrant) return true;
                    return fnAddAction(pilotSpecMgr, def) != 0;
                }
            }
            cur = *reinterpret_cast<const uintptr_t*>(cur);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WritePilotExperienceSEH(void* pilot, float xp) {
    if (!pilot) return false;
    __try {
        *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pilot) + 0x59C) = xp;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PilotAddExperienceSEH(void* pilot, float delta) {
    if (!pilot) return false;
    __try {
        reinterpret_cast<FnPilotAddExperience>(kAddrPilotAddExperience)(pilot, delta);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PilotHavePerkByNameSEH(void* pilot, const char* perkName) {
    if (!pilot || !perkName || perkName[0] == '\0') return false;
    __try {
        void* perks = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(pilot) + 0x5AC);
        if (!perks) return false;
        EngineString es{0};
        reinterpret_cast<FnStrCtor>(kAddrStrCtor)(&es, perkName);
        const int has = reinterpret_cast<FnPilotPerksHavePerk>(kAddrPilotPerksHavePerk)(perks, &es);
        reinterpret_cast<FnStrDtor>(kAddrStrDtor)(&es);
        return has != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SpecialMgrHasActionByNameSEH(void* pilot, const char* perkName) {
    if (!pilot || !perkName || perkName[0] == '\0') return false;
    __try {
        void* defMgr = reinterpret_cast<FnGetSpecDefMgr>(kAddrGetSpecialActionDefMgr)();
        if (!defMgr) return false;
        const uintptr_t head = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<const uint8_t*>(defMgr) + 0x08);
        if (!head) return false;
        void* pilotSpecMgr = reinterpret_cast<uint8_t*>(pilot) + 0x6A0;
        auto fnFindByType = reinterpret_cast<FnSpecMgrFindByType>(kAddrSpecMgrFindByType);
        uintptr_t cur = *reinterpret_cast<const uintptr_t*>(head);
        for (int guard = 0; cur && cur != head && guard < 512; ++guard) {
            void* def = *reinterpret_cast<void* const*>(cur + 0x08);
            if (def) {
                auto** vtbl = *reinterpret_cast<void***>(def);
                const void* nameStr36 = reinterpret_cast<FnSpecDefGetName>(vtbl[0x30 / 4])(def);
                const char* cstr = nameStr36
                    ? *reinterpret_cast<const char* const*>(reinterpret_cast<const uint8_t*>(nameStr36) + 0x1C)
                    : nullptr;
                if (cstr && EqualsIgnoreCase(cstr, perkName)) {
                    const uint32_t actionType = reinterpret_cast<FnSpecDefGetType>(vtbl[0x14 / 4])(def);
                    const int32_t defLevel = reinterpret_cast<FnSpecDefGetLevel>(vtbl[0x20 / 4])(def);
                    void* owned = fnFindByType(pilotSpecMgr, actionType);
                    if (!owned) return false;
                    auto** ownVtbl = *reinterpret_cast<void***>(owned);
                    return reinterpret_cast<FnSpecDefGetLevel>(ownVtbl[0x20 / 4])(owned) >= defLevel;
                }
            }
            cur = *reinterpret_cast<const uintptr_t*>(cur);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* ResolveWorldManagerSimpleSEH() {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return nullptr;
        return *reinterpret_cast<void* const*>(root);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool IsLuaAliveSimpleSEH() {
    __try {
        return *reinterpret_cast<void* const*>(kAddrLuaState) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool LoadNamedLevelSEH(const char* levelName) {
    if (!levelName || levelName[0] == '\0') return false;
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        void* wm = root ? *reinterpret_cast<void* const*>(root) : nullptr;
        if (!wm) return false;
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(wm) + 0x16C) = 1u;
        reinterpret_cast<FnStartLevel>(kAddrStartLevel)(wm, levelName, 1);
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(wm) + 0x1B4) = 0u;
        reinterpret_cast<FnSetState>(kAddrSetState)(reinterpret_cast<uint8_t*>(wm) + 0x11C, 0x0A);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CheckXmlObjIsTypeSEH(void* itemObj, uint32_t typeId) {
    if (!itemObj) return false;
    __try {
        void* iface = reinterpret_cast<uint8_t*>(itemObj) + 0x04;
        auto** vtbl = *reinterpret_cast<void***>(iface);
        if (!vtbl) return false;
        return reinterpret_cast<FnXmlObjIsType>(vtbl[1])(iface, typeId) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int CollectMotherShipCargoSEH(void* mothership, RawInventorySlotInfo* outItems, int maxItems) {
    if (!mothership || !outItems || maxItems <= 0) return 0;
    int total = 0;
    __try {
        void* inv = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(mothership) + 0xEE0);
        if (!inv) return 0;
        auto* invBytes = reinterpret_cast<uint8_t*>(inv);
        void* slotsList = invBytes + 0x3C;
        const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(invBytes + 0x44), 0, 512);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);

        for (int32_t i = 0; i < slotCount && total < maxItems; ++i) {
            fnSeek(slotsList, i);
            void* node = *reinterpret_cast<void**>(invBytes + 0x48);
            void* slot = node ? *reinterpret_cast<void**>(node) : nullptr;
            if (!slot) continue;

            void* itemObj = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(slot) + 0x3C);
            if (!itemObj) continue;
            if (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x20) != 0) {
                continue;
            }
            const int32_t count = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(slot) + 0x70);
            if (count <= 0) continue;

            RawInventorySlotInfo info{};
            info.rawCount = count;
            info.isShip = IsShipCarcassSEH(itemObj) || CheckXmlObjIsTypeSEH(itemObj, 2u);
            if (info.isShip) {
                ReadShipHullTemplateSEH(itemObj, info.name, sizeof(info.name));
            } else {
                ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(itemObj) + 0x9C, info.name, sizeof(info.name));
                info.isRocket = CheckXmlObjIsTypeSEH(itemObj, 0x15u);
                if (info.isRocket) {
                    const int32_t ps = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x7A0);
                    info.packSize = (ps > 1 && ps <= 1000) ? ps : 1;
                }
            }
            if (info.name[0] != '\0') {
                outItems[total++] = info;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return total;
}

bool AddInventoryItemSEH(void* mothership, const char* name, int32_t count, bool isShip) {
    if (!mothership || !name || name[0] == '\0' || count <= 0) return false;
    __try {
        void* inv = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(mothership) + 0xEE0);
        if (!inv) return false;
        auto fnAdd = reinterpret_cast<FnInventoryAdd>(isShip ? kAddrInventoryAddShip : kAddrInventoryAddModule);
        return fnAdd(inv, name, count) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string EscapeLuaString(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == '\\' || ch == '"') {
            out.push_back('\\');
        }
        out.push_back(ch);
    }
    return out;
}

std::vector<std::string> ReadShipModulesVec(void* ship) {
    char raw[64][64] = {};
    const int n = CollectShipModulesSEH(ship, raw, 64);
    std::vector<std::string> out;
    out.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        out.emplace_back(raw[i]);
    }
    return out;
}

bool ApplyShipModulesVec(void* ship, const std::vector<std::string>& mods) {
    std::vector<const char*> ptrs;
    ptrs.reserve(mods.size());
    for (const auto& m : mods) {
        ptrs.push_back(m.c_str());
    }
    uint8_t status[64] = {};
    const bool ok = ApplyShipModulesSEH(
        ship, ptrs.empty() ? nullptr : ptrs.data(), static_cast<int>(ptrs.size()), status);
    for (size_t i = 0; i < mods.size() && i < 64; ++i) {
        if (status[i] == 1) {
            MP_LOG_ERROR("[FLEET] Failed to create module '%s' for ship %p", mods[i].c_str(), ship);
        } else if (status[i] == 2) {
            MP_LOG_ERROR("[FLEET] Failed to mount module '%s' onto ship %p", mods[i].c_str(), ship);
        }
    }
    return ok;
}

void ShowScreenMessage(const char* msg) {
    if (!msg) return;
    std::string lua = "if OutputToScreenLog then OutputToScreenLog(\"";
    lua += EscapeLuaString(msg);
    lua += "\", 6.0) end\n";
    MpHooks::RunLuaString(lua.c_str());
}

std::wstring GetSiblingPath(const wchar_t* fileName) {
    HMODULE hMod = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ExportLocalPlayerFleet),
            &hMod) || !hMod) {
        return fileName;
    }
    wchar_t buf[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(hMod, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return fileName;
    }
    std::wstring path(buf, len);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return fileName;
    }
    return path.substr(0, slash + 1) + fileName;
}

bool ContainsStrCI(const std::vector<std::string>& vec, const char* needle) {
    for (const auto& s : vec) {
        if (EqualsIgnoreCase(s.c_str(), needle)) return true;
    }
    return false;
}

const FleetPilotProfile* FindPilotCI(const FleetProfile& fp, const char* pilotId) {
    for (const auto& p : fp.pilots) {
        if (EqualsIgnoreCase(p.pilotId.c_str(), pilotId)) return &p;
    }
    return nullptr;
}

int FindCargoCountCI(const FleetProfile& fp, const char* itemName) {
    int total = 0;
    for (const auto& item : fp.mothershipCargo) {
        if (EqualsIgnoreCase(item.name.c_str(), itemName)) total += item.count;
    }
    return total;
}

enum class SpikeTestStage {
    Init = 0,
    WaitMapA,
    WaitSpawnA,
    ExportMapA,
    WaitMapB,
    ImportMapB,
    WaitImportB,
    VerifyMapB,
    Done,
};

void TickSpike1AutomatedTest() {
    static int s_enabled = -1;
    if (s_enabled < 0) {
        char envBuf[16] = {};
        const DWORD n = GetEnvironmentVariableA("SW_MP_SPIKE1_TEST", envBuf, sizeof(envBuf));
        s_enabled = (n > 0 && std::strcmp(envBuf, "1") == 0) ? 1 : 0;
        if (s_enabled == 1) {
            MP_LOG_INFO("[SPIKE1-E2E] Automated live Spike 1 test enabled");
        }
    }
    if (s_enabled != 1) return;

    static SpikeTestStage s_stage = SpikeTestStage::Init;
    static int s_ticks = 0;
    static void* s_mapAMothership = nullptr;
    static float s_exportedAceXp = 0.0f;

    ++s_ticks;
    switch (s_stage) {
    case SpikeTestStage::Init: {
        if (ResolveWorldManagerSimpleSEH() != nullptr && s_ticks >= 25) {
            MP_LOG_INFO("[SPIKE1-E2E] Stage Init -> loading Map A ('mp_arena')...");
            if (!MpHooks::LoadEmptyArenaLevel()) {
                MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (LoadEmptyArenaLevel failed)");
                Logger::Shutdown();
                TerminateProcess(GetCurrentProcess(), 1);
            }
            s_stage = SpikeTestStage::WaitMapA;
            s_ticks = 0;
        }
        break;
    }
    case SpikeTestStage::WaitMapA: {
        if (MpHooks::IsArenaReadyForSpawn() && s_ticks >= 30) {
            MP_LOG_INFO("[SPIKE1-E2E] Stage WaitMapA -> spawning Player fleet on mp_arena...");
            const char* kSpawnLua =
                "local pTeam = CreateTeam(PLAYER_TEAM)\n"
                "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
                "local ms = CreateCarcass(\"Mothership\", Vector3(0, 0, 0), Vector3(0, 0, 1))\n"
                "if ms then\n"
                "  local plH = CreatePilot(\"Hero\")\n"
                "  if plH then ms:AssignPilot(plH) end\n"
                "  local flMs = pGrp:CreateFlight(PLAYER_MOTHERSHIP)\n"
                "  if flMs then flMs:AddShip(ms) end\n"
                "  ms:AddModule(\"Turret_BG2\")\n"
                "end\n"
                "local f1 = CreateCarcass(\"Excalibur_pl0\", Vector3(30, 0, 20), Vector3(0, 0, 1))\n"
                "if f1 then\n"
                "  local plA = CreatePilot(\"Ace\")\n"
                "  if plA then f1:AssignPilot(plA) end\n"
                "  local fl1 = pGrp:CreateFlight(\"SPIKE_FLT_1\")\n"
                "  if fl1 then fl1:AddShip(f1) end\n"
                "  f1:AddModule(\"LC2\")\n"
                "  f1:AddModule(\"ECM1\")\n"
                "end\n"
                "local f2 = CreateCarcass(\"Stormcrow_pl0\", Vector3(-30, 0, 20), Vector3(0, 0, 1))\n"
                "if f2 then\n"
                "  local plC = CreatePilot(\"Corsair\")\n"
                "  if plC then f2:AssignPilot(plC) end\n"
                "  local fl2 = pGrp:CreateFlight(\"SPIKE_FLT_2\")\n"
                "  if fl2 then fl2:AddShip(f2) end\n"
                "  f2:AddModule(\"VC2\")\n"
                "end\n"
                "if SetPlayerCredits then SetPlayerCredits(77777) end\n"
                "if ms and ms.AddModuleToInventory then ms:AddModuleToInventory(\"AC2\", 3) end\n"
                "if AddPlayerExperience then AddPlayerExperience(500) end\n";
            if (!MpHooks::RunLuaString(kSpawnLua)) {
                MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (RunLuaString MapA spawn failed)");
                Logger::Shutdown();
                TerminateProcess(GetCurrentProcess(), 1);
            }
            s_stage = SpikeTestStage::WaitSpawnA;
            s_ticks = 0;
        } else if (s_ticks > 600) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (timeout waiting for MapA)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        break;
    }
    case SpikeTestStage::WaitSpawnA: {
        if (s_ticks >= 20) {
            s_stage = SpikeTestStage::ExportMapA;
            s_ticks = 0;
        }
        break;
    }
    case SpikeTestStage::ExportMapA: {
        void* ptA = nullptr;
        void* msA = nullptr;
        if (!ResolvePlayerTeamAndMotherShipSEH(&ptA, &msA) || !msA) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (MapA PlayerTeam/Mothership missing)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        s_mapAMothership = msA;

        LivePilotSlot liveA[32] = {};
        const int nA = CollectLivePilotsSEH(msA, liveA, 32);
        void* acePilot = nullptr;
        void* corsairPilot = nullptr;
        for (int i = 0; i < nA; ++i) {
            char buf[128] = {};
            ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(liveA[i].pilot) + 0x9C, buf, sizeof(buf));
            if (EqualsIgnoreCase(buf, "Ace")) acePilot = liveA[i].pilot;
            if (EqualsIgnoreCase(buf, "Corsair")) corsairPilot = liveA[i].pilot;
        }
        if (!acePilot || !corsairPilot) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (Ace=%p Corsair=%p missing on MapA, liveCount=%d)",
                         acePilot, corsairPilot, nA);
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }

        float curXp = 0.0f;
        char dummyPerks[128][64] = {};
        int dummyCnt = 0;
        ReadPilotXpAndPassivePerksSEH(acePilot, curXp, dummyPerks, 128, dummyCnt);
        MP_LOG_INFO("[SPIKE1-E2E] MapA Ace XP after Lua AddPlayerExperience(500): %.1f", curXp);
        if (curXp < 450.0f) {
            PilotAddExperienceSEH(acePilot, 500.0f);
            ReadPilotXpAndPassivePerksSEH(acePilot, curXp, dummyPerks, 128, dummyCnt);
            MP_LOG_INFO("[SPIKE1-E2E] MapA Ace XP after Pilot::AddExperience(500): %.1f", curXp);
        }
        const bool gPass = GrantPassivePerkSEH(acePilot, "Hard_to_Kill");
        const bool gAct = GrantActivePerkSEH(acePilot, "boost_1");
        const bool gCor = GrantPassivePerkSEH(corsairPilot, "Fearless");
        MP_LOG_INFO("[SPIKE1-E2E] MapA grant perks: Ace(Hard_to_Kill=%d, boost_1=%d) Corsair(Fearless=%d)",
                    gPass ? 1 : 0, gAct ? 1 : 0, gCor ? 1 : 0);

        FleetProfile exported{};
        if (!ExportLocalPlayerFleet(exported)) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (ExportLocalPlayerFleet MapA failed)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        const FleetPilotProfile* expAce = FindPilotCI(exported, "Ace");
        s_exportedAceXp = expAce ? expAce->experience : 0.0f;
        const std::wstring profilePath = GetSiblingPath(L"spike1_test.profile");
        if (!SaveFleetProfileToFile(profilePath, exported)) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (SaveFleetProfileToFile failed)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        MP_LOG_INFO("[SPIKE1-E2E] MapA exported & saved to spike1_test.profile (Ace XP=%.1f, passive=%zu, active=%zu, credits=%d)",
                    s_exportedAceXp,
                    expAce ? expAce->passivePerks.size() : 0u,
                    expAce ? expAce->activePerks.size() : 0u,
                    exported.credits);

        MP_LOG_INFO("[SPIKE1-E2E] Loading Map B ('level_1_01')...");
        if (!LoadNamedLevelSEH("level_1_01")) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (LoadNamedLevelSEH('level_1_01') failed)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        s_stage = SpikeTestStage::WaitMapB;
        s_ticks = 0;
        break;
    }
    case SpikeTestStage::WaitMapB: {
        static int s_bSettled = 0;
        void* ptB = nullptr;
        void* msB = nullptr;
        if (IsLuaAliveSimpleSEH() && ResolvePlayerTeamAndMotherShipSEH(&ptB, &msB) && msB && msB != s_mapAMothership) {
            ++s_bSettled;
            if (s_bSettled >= 30) {
                MP_LOG_INFO("[SPIKE1-E2E] Stage WaitMapB -> level_1_01 ready (msB=%p != msA=%p)", msB, s_mapAMothership);
                s_stage = SpikeTestStage::ImportMapB;
                s_ticks = 0;
            }
        } else if (s_ticks > 900) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (timeout waiting for level_1_01)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        break;
    }
    case SpikeTestStage::ImportMapB: {
        FleetProfile beforeB{};
        ExportLocalPlayerFleet(beforeB);
        const FleetPilotProfile* beforeAce = FindPilotCI(beforeB, "Ace");
        MP_LOG_INFO("[SPIKE1-E2E] MapB BEFORE import: credits=%d pilots=%zu AcePresent=%d AceXP=%.1f",
                    beforeB.credits, beforeB.pilots.size(),
                    beforeAce ? 1 : 0, beforeAce ? beforeAce->experience : -1.0f);

        FleetProfile loaded{};
        const std::wstring profilePath = GetSiblingPath(L"spike1_test.profile");
        if (!LoadFleetProfileFromFile(profilePath, loaded) || !ImportLocalPlayerFleet(loaded)) {
            MP_LOG_ERROR("[SPIKE1-E2E] RESULT: FAIL (Load/Import on MapB failed)");
            Logger::Shutdown();
            TerminateProcess(GetCurrentProcess(), 1);
        }
        s_stage = SpikeTestStage::WaitImportB;
        s_ticks = 0;
        break;
    }
    case SpikeTestStage::WaitImportB: {
        if (s_ticks >= 15) {
            s_stage = SpikeTestStage::VerifyMapB;
            s_ticks = 0;
        }
        break;
    }
    case SpikeTestStage::VerifyMapB: {
        FleetProfile afterB{};
        const bool expOk = ExportLocalPlayerFleet(afterB);
        const FleetPilotProfile* ace = FindPilotCI(afterB, "Ace");
        const FleetPilotProfile* corsair = FindPilotCI(afterB, "Corsair");

        void* ptB = nullptr;
        void* msB = nullptr;
        ResolvePlayerTeamAndMotherShipSEH(&ptB, &msB);
        LivePilotSlot liveB[32] = {};
        const int nB = msB ? CollectLivePilotsSEH(msB, liveB, 32) : 0;
        void* acePtr = nullptr;
        void* corsairPtr = nullptr;
        for (int i = 0; i < nB; ++i) {
            char buf[128] = {};
            ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(liveB[i].pilot) + 0x9C, buf, sizeof(buf));
            if (EqualsIgnoreCase(buf, "Ace")) acePtr = liveB[i].pilot;
            if (EqualsIgnoreCase(buf, "Corsair")) corsairPtr = liveB[i].pilot;
        }

        const bool cCredits = (afterB.credits == 77777);
        const bool cAce = (ace != nullptr) && (std::fabs(ace->experience - s_exportedAceXp) < 0.05f) && (ace->experience >= 400.0f);
        const bool cPass = ace && ContainsStrCI(ace->passivePerks, "Hard_to_Kill") && PilotHavePerkByNameSEH(acePtr, "Hard_to_Kill");
        const bool cAct = ace && ContainsStrCI(ace->activePerks, "boost_1") && SpecialMgrHasActionByNameSEH(acePtr, "boost_1");
        const bool cCorsairSpawn = (corsair != nullptr) &&
                                   EqualsIgnoreCase(corsair->shipHull.c_str(), "Stormcrow_pl0") &&
                                   (corsair->experience >= 400.0f) &&
                                   ContainsStrCI(corsair->passivePerks, "Fearless") &&
                                   PilotHavePerkByNameSEH(corsairPtr, "Fearless") &&
                                   ContainsStrCI(corsair->mountedModules, "VC2");
        const int ac2Cargo = FindCargoCountCI(afterB, "AC2");
        const bool cGear = (ac2Cargo >= 3) && ace && ContainsStrCI(ace->mountedModules, "LC2");
        const bool allPass = expOk && cCredits && cAce && cPass && cAct && cCorsairSpawn && cGear;

        MP_LOG_INFO("[SPIKE1-E2E] VerifyMapB: credits=%d(%d) ace=%d(xp=%.1f vs %.1f) passive=%d active=%d corsairSpawn=%d cargoAC2=%d gearLC2=%d",
                    afterB.credits, cCredits ? 1 : 0,
                    ace ? 1 : 0, ace ? ace->experience : -1.0f, s_exportedAceXp,
                    cPass ? 1 : 0, cAct ? 1 : 0, cCorsairSpawn ? 1 : 0, ac2Cargo,
                    (ace && ContainsStrCI(ace->mountedModules, "LC2")) ? 1 : 0);
        MP_LOG_INFO("[SPIKE1-E2E] RESULT: %s", allPass ? "PASS" : "FAIL");
        s_stage = SpikeTestStage::Done;
        Logger::Shutdown();
        TerminateProcess(GetCurrentProcess(), allPass ? 0u : 1u);
        break;
    }
    case SpikeTestStage::Done:
        break;
    }
}

} // namespace

std::wstring GetDefaultSpikeProfilePath() {
    return GetSiblingPath(L"spike1_fleet.profile");
}

bool ExportLocalPlayerFleet(FleetProfile& outProfile) {
    void* playerTeam = nullptr;
    void* mothership = nullptr;
    if (!ResolvePlayerTeamAndMotherShipSEH(&playerTeam, &mothership)) {
        MP_LOG_ERROR("[SPIKE1] Export aborted: PlayerTeam or MotherShip not found on current map");
        return false;
    }

    FleetProfile fp{};
    fp.schemaVersion = 1;
    fp.revision = 1;
    fp.credits = 0;
    ReadTeamCreditsSEH(playerTeam, fp.credits);

    char msHull[128] = {};
    ReadShipHullTemplateSEH(mothership, msHull, sizeof(msHull));
    fp.mothershipHull = msHull;
    fp.mothershipModules = ReadShipModulesVec(mothership);

    RawInventorySlotInfo rawCargo[256] = {};
    const int cargoCount = CollectMotherShipCargoSEH(mothership, rawCargo, 256);
    for (int i = 0; i < cargoCount; ++i) {
        FleetInventoryItem item{};
        item.name = rawCargo[i].name;
        item.isShip = rawCargo[i].isShip;
        if (!item.isShip && rawCargo[i].isRocket && rawCargo[i].packSize > 1) {
            item.count = std::max(1, rawCargo[i].rawCount / rawCargo[i].packSize);
        } else {
            item.count = rawCargo[i].rawCount;
        }
        fp.mothershipCargo.push_back(std::move(item));
    }

    LivePilotSlot liveSlots[32] = {};
    const int pilotCount = CollectLivePilotsSEH(mothership, liveSlots, 32);
    for (int i = 0; i < pilotCount; ++i) {
        const auto& slot = liveSlots[i];
        FleetPilotProfile p{};

        char pId[128] = {};
        ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(slot.pilot) + 0x9C, pId, sizeof(pId));
        if (pId[0] == '\0') continue;
        p.pilotId = pId;
        p.isMothershipPilot = slot.isMothership;
        p.docked = slot.docked;
        p.dead = false;

        if (slot.ship) {
            char sHull[128] = {};
            ReadShipHullTemplateSEH(slot.ship, sHull, sizeof(sHull));
            p.shipHull = sHull;
            if (!slot.isMothership) {
                p.mountedModules = ReadShipModulesVec(slot.ship);
            }
        }

        char passiveBuf[128][64] = {};
        int passiveCount = 0;
        ReadPilotXpAndPassivePerksSEH(slot.pilot, p.experience, passiveBuf, 128, passiveCount);
        for (int k = 0; k < passiveCount; ++k) {
            p.passivePerks.emplace_back(passiveBuf[k]);
        }

        char activeBuf[64][64] = {};
        int activeCount = 0;
        CollectPilotActivePerksSEH(slot.pilot, activeBuf, 64, activeCount);
        std::unordered_set<std::string> seenActive;
        for (int k = 0; k < activeCount; ++k) {
            if (seenActive.insert(activeBuf[k]).second) {
                p.activePerks.emplace_back(activeBuf[k]);
            }
        }

        fp.pilots.push_back(std::move(p));
    }

    outProfile = std::move(fp);
    MP_LOG_INFO("[SPIKE1] Exported fleet: credits=%d msHull='%s' msMods=%zu cargo=%zu pilots=%zu",
                outProfile.credits, outProfile.mothershipHull.c_str(),
                outProfile.mothershipModules.size(), outProfile.mothershipCargo.size(),
                outProfile.pilots.size());
    for (const auto& p : outProfile.pilots) {
        MP_LOG_INFO("[SPIKE1]   Pilot '%s': ship='%s' docked=%d xp=%.1f mods=%zu passive=%zu active=%zu",
                    p.pilotId.c_str(), p.shipHull.c_str(), p.docked ? 1 : 0, p.experience,
                    p.mountedModules.size(), p.passivePerks.size(), p.activePerks.size());
    }
    return true;
}

bool ReadLivePilotState(void* pilot, float& outXp,
                        std::vector<std::string>& outPassive,
                        std::vector<std::string>& outActive) {
    outXp = 0.0f;
    outPassive.clear();
    outActive.clear();
    if (!pilot) return false;

    char passiveBuf[128][64] = {};
    int passiveCount = 0;
    ReadPilotXpAndPassivePerksSEH(pilot, outXp, passiveBuf, 128, passiveCount);
    for (int k = 0; k < passiveCount; ++k) {
        outPassive.emplace_back(passiveBuf[k]);
    }

    char activeBuf[64][64] = {};
    int activeCount = 0;
    CollectPilotActivePerksSEH(pilot, activeBuf, 64, activeCount);
    std::unordered_set<std::string> seenActive;
    for (int k = 0; k < activeCount; ++k) {
        if (seenActive.insert(activeBuf[k]).second) {
            outActive.emplace_back(activeBuf[k]);
        }
    }
    return true;
}

bool ApplyPilotProfileToLiveShip(void* pilot, void* ship, const FleetPilotProfile& profile) {
    if (!pilot) return false;
    if (!profile.isMothershipPilot && ship && !profile.mountedModules.empty()) {
        ApplyShipModulesVec(ship, profile.mountedModules);
    }
    for (const auto& perkName : profile.passivePerks) {
        GrantPassivePerkSEH(pilot, perkName.c_str());
    }
    for (const auto& actName : profile.activePerks) {
        GrantActivePerkSEH(pilot, actName.c_str());
    }
    WritePilotExperienceSEH(pilot, profile.experience);
    return true;
}

bool ApplyModulesToLiveShip(void* ship, const std::vector<std::string>& modules) {
    if (!ship) return false;
    return ApplyShipModulesVec(ship, modules);
}

bool ExportSideFleet(const char* sideName, void* mothershipOverride, FleetProfile& outProfile) {
    if (!sideName || sideName[0] == '\0') return false;
    if (EqualsIgnoreCase(sideName, "Player")) {
        return ExportLocalPlayerFleet(outProfile);
    }

    FleetProfile fp{};
    fp.schemaVersion = 1;
    fp.revision = 1;
    // Non-local teams (e.g. MP_Ally_Team) have no PlayerTeam+0x10C credits field on Host.
    fp.credits = -1;
    if (mothershipOverride) {
        char hullBuf[128] = {};
        ReadShipHullTemplateSEH(mothershipOverride, hullBuf, sizeof(hullBuf));
        fp.mothershipHull = hullBuf;
        fp.mothershipModules = ReadShipModulesVec(mothershipOverride);

        RawInventorySlotInfo rawCargo[256] = {};
        const int cargoCount = CollectMotherShipCargoSEH(mothershipOverride, rawCargo, 256);
        for (int i = 0; i < cargoCount; ++i) {
            FleetInventoryItem item{};
            item.name = rawCargo[i].name;
            item.isShip = rawCargo[i].isShip;
            if (!item.isShip && rawCargo[i].isRocket && rawCargo[i].packSize > 1) {
                item.count = std::max(1, rawCargo[i].rawCount / rawCargo[i].packSize);
            } else {
                item.count = rawCargo[i].rawCount;
            }
            fp.mothershipCargo.push_back(std::move(item));
        }
    }

    LivePilotSlot liveSlots[32] = {};
    const int pilotCount = CollectLivePilotsForSideSEH(sideName, mothershipOverride, liveSlots, 32);
    for (int i = 0; i < pilotCount; ++i) {
        const auto& slot = liveSlots[i];
        FleetPilotProfile p{};
        char pId[128] = {};
        ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(slot.pilot) + 0x9C, pId, sizeof(pId));
        if (pId[0] == '\0') continue;
        p.pilotId = pId;
        p.isMothershipPilot = slot.isMothership;
        p.docked = slot.docked;
        p.dead = false;
        if (slot.ship) {
            char sHull[128] = {};
            ReadShipHullTemplateSEH(slot.ship, sHull, sizeof(sHull));
            p.shipHull = sHull;
            if (!slot.isMothership) {
                p.mountedModules = ReadShipModulesVec(slot.ship);
            }
        }
        ReadLivePilotState(slot.pilot, p.experience, p.passivePerks, p.activePerks);
        fp.pilots.push_back(std::move(p));
    }

    outProfile = std::move(fp);
    return !outProfile.pilots.empty() || mothershipOverride != nullptr;
}

void RegisterRuntimeHullTemplate(const char* runtimeName, const char* xmlHull) {
    if (!runtimeName || !runtimeName[0] || !xmlHull || !xmlHull[0]) return;
    if (std::strncmp(xmlHull, "MP_", 3) == 0) return;
    std::lock_guard<std::mutex> lock(g_runtimeHullMutex);
    g_runtimeHullByTag[ToLowerKey(runtimeName)] = xmlHull;
}

void ClearRuntimeHullTemplates() {
    std::lock_guard<std::mutex> lock(g_runtimeHullMutex);
    g_runtimeHullByTag.clear();
}

bool ImportLocalPlayerFleet(const FleetProfile& profile) {
    void* playerTeam = nullptr;
    void* mothership = nullptr;
    if (!ResolvePlayerTeamAndMotherShipSEH(&playerTeam, &mothership)) {
        MP_LOG_ERROR("[SPIKE1] Import aborted: PlayerTeam or MotherShip not found on current map");
        return false;
    }

    if (profile.credits >= 0) {
        WriteTeamCreditsSEH(playerTeam, profile.credits);
        MpHooks::SetPlayerCreditsNative(static_cast<uint32_t>(profile.credits));
    }

    if (!profile.mothershipModules.empty()) {
        ApplyShipModulesVec(mothership, profile.mothershipModules);
    }

    // Collect currently live player pilots
    LivePilotSlot liveSlots[32] = {};
    int liveCount = CollectLivePilotsSEH(mothership, liveSlots, 32);

    auto findLiveById = [&](const std::string& targetId, LivePilotSlot& outSlot) -> bool {
        for (int i = 0; i < liveCount; ++i) {
            char buf[128] = {};
            ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(liveSlots[i].pilot) + 0x9C, buf, sizeof(buf));
            if (EqualsIgnoreCase(buf, targetId.c_str())) {
                outSlot = liveSlots[i];
                return true;
            }
        }
        return false;
    };

    // Spawn any missing non-dead fighter pilots first via Lua
    std::vector<const FleetPilotProfile*> toSpawn;
    for (const auto& p : profile.pilots) {
        if (p.dead || p.isMothershipPilot || p.shipHull.empty()) continue;
        LivePilotSlot tmp{};
        if (!findLiveById(p.pilotId, tmp)) {
            toSpawn.push_back(&p);
        }
    }
    if (!toSpawn.empty()) {
        std::string lua = "local ms = GetPlayerMotherShip and GetPlayerMotherShip() or nil\n";
        lua += "if ms then\n";
        lua += "  local pos = ms:GetPosition()\n";
        lua += "  local pTeam = CreateTeam(PLAYER_TEAM)\n";
        lua += "  local grp = pTeam and pTeam:CreateGroup(PLAYER_GROUP) or nil\n";
        for (size_t i = 0; i < toSpawn.size(); ++i) {
            const auto* p = toSpawn[i];
            const std::string hullEsc = EscapeLuaString(p->shipHull);
            const std::string pidEsc = EscapeLuaString(p->pilotId);
            const std::string dockStmt = p->docked
                ? ("s" + std::to_string(i) + ":ToHangar(ms)")
                : "";
            char seg[768] = {};
            std::snprintf(
                seg, sizeof(seg),
                "  local s%zu = CreateCarcass(\"%s\", pos + Vector3(%.1f, 0, 18.0), Vector3(0, 0, 1))\n"
                "  if s%zu then\n"
                "    local pl%zu = CreatePilot(\"%s\")\n"
                "    if pl%zu then s%zu:AssignPilot(pl%zu) end\n"
                "    if grp then local fl = grp:CreateFlight(\"SPIKE_IMP_%zu\"); if fl then fl:AddShip(s%zu) end end\n"
                "    %s\n"
                "  end\n",
                i, hullEsc.c_str(), -30.0f + static_cast<float>(i) * 15.0f,
                i, i, pidEsc.c_str(),
                i, i, i,
                i, i,
                dockStmt.c_str());
            lua += seg;
        }
        lua += "end\n";
        MpHooks::RunLuaString(lua.c_str());
        liveCount = CollectLivePilotsSEH(mothership, liveSlots, 32);
    }

    int appliedPilots = 0;
    for (const auto& p : profile.pilots) {
        if (p.dead) continue;
        LivePilotSlot slot{};
        if (!findLiveById(p.pilotId, slot)) {
            MP_LOG_ERROR("[SPIKE1] Import: pilot '%s' not found and could not be spawned", p.pilotId.c_str());
            continue;
        }

        if (!p.isMothershipPilot && slot.ship && !p.mountedModules.empty()) {
            ApplyShipModulesVec(slot.ship, p.mountedModules);
        }

        for (const auto& perkName : p.passivePerks) {
            if (!GrantPassivePerkSEH(slot.pilot, perkName.c_str())) {
                MP_LOG_ERROR("[SPIKE1]   Pilot '%s': failed passive perk '%s'", p.pilotId.c_str(), perkName.c_str());
            }
        }
        for (const auto& actName : p.activePerks) {
            if (!GrantActivePerkSEH(slot.pilot, actName.c_str())) {
                MP_LOG_ERROR("[SPIKE1]   Pilot '%s': failed active perk '%s'", p.pilotId.c_str(), actName.c_str());
            }
        }

        // Apply XP last so perk acquisition never overwrites the saved float experience
        WritePilotExperienceSEH(slot.pilot, p.experience);
        ++appliedPilots;
    }

    // Add missing cargo delta only (safe across repeated imports on same map)
    RawInventorySlotInfo curCargo[256] = {};
    const int curCount = CollectMotherShipCargoSEH(mothership, curCargo, 256);
    std::unordered_map<std::string, int32_t> existingCounts;
    for (int i = 0; i < curCount; ++i) {
        std::string key = curCargo[i].name;
        for (char& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        int32_t effCount = curCargo[i].rawCount;
        if (!curCargo[i].isShip && curCargo[i].isRocket && curCargo[i].packSize > 1) {
            effCount = std::max(1, effCount / curCargo[i].packSize);
        }
        existingCounts[key] += effCount;
    }
    int addedCargoStacks = 0;
    for (const auto& item : profile.mothershipCargo) {
        std::string key = item.name;
        for (char& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        const int32_t already = existingCounts[key];
        if (item.count > already) {
            const int32_t delta = item.count - already;
            if (AddInventoryItemSEH(mothership, item.name.c_str(), delta, item.isShip)) {
                existingCounts[key] += delta;
                ++addedCargoStacks;
            }
        }
    }

    MP_LOG_INFO("[SPIKE1] Imported fleet: credits=%d appliedPilots=%d/%zu addedCargoStacks=%d",
                profile.credits, appliedPilots, profile.pilots.size(), addedCargoStacks);
    return appliedPilots > 0;
}

void TickSpike1Hotkeys() {
    TickSpike1AutomatedTest();
    static bool s_prevF9 = false;
    static bool s_prevF10 = false;

    const bool ctrlHeld = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool f9Now = ctrlHeld && ((GetAsyncKeyState(VK_F9) & 0x8000) != 0);
    const bool f10Now = ctrlHeld && ((GetAsyncKeyState(VK_F10) & 0x8000) != 0);

    if (f9Now && !s_prevF9) {
        FleetProfile fp{};
        if (ExportLocalPlayerFleet(fp)) {
            const std::wstring path = GetDefaultSpikeProfilePath();
            if (SaveFleetProfileToFile(path, fp)) {
                char msg[160] = {};
                std::snprintf(msg, sizeof(msg), "[SPIKE 1] Exported %zu pilots, %d Cr -> spike1_fleet.profile",
                              fp.pilots.size(), fp.credits);
                ShowScreenMessage(msg);
                MP_LOG_INFO("[SPIKE1] Saved profile to %ls", path.c_str());
            } else {
                ShowScreenMessage("[SPIKE 1] Export failed: cannot write spike1_fleet.profile");
            }
        } else {
            ShowScreenMessage("[SPIKE 1] Export skipped: no active Player fleet");
        }
    }

    if (f10Now && !s_prevF10) {
        const std::wstring path = GetDefaultSpikeProfilePath();
        FleetProfile fp{};
        if (LoadFleetProfileFromFile(path, fp)) {
            if (ImportLocalPlayerFleet(fp)) {
                char msg[160] = {};
                std::snprintf(msg, sizeof(msg), "[SPIKE 1] Imported %zu pilots, %d Cr from spike1_fleet.profile",
                              fp.pilots.size(), fp.credits);
                ShowScreenMessage(msg);
            } else {
                ShowScreenMessage("[SPIKE 1] Import failed: see sw_mp.log");
            }
        } else {
            ShowScreenMessage("[SPIKE 1] spike1_fleet.profile not found (press Ctrl+F9 first)");
        }
    }

    s_prevF9 = f9Now;
    s_prevF10 = f10Now;
}

bool ReadShipPilotProgress(void* ship, float& outXp,
                           std::vector<std::string>& outPassivePerks,
                           std::vector<std::string>& outActivePerks) {
    outXp = 0.0f;
    outPassivePerks.clear();
    outActivePerks.clear();
    if (!ship || !IsShipCarcassSEH(ship)) {
        return false;
    }
    void* pilot = ShipGetPilotSEH(ship);
    if (!pilot) {
        return false;
    }
    char passiveBuf[64][64] = {};
    int passiveCount = 0;
    if (!ReadPilotXpAndPassivePerksSEH(pilot, outXp, passiveBuf, 64, passiveCount)) {
        return false;
    }
    char activeBuf[64][64] = {};
    int activeCount = 0;
    CollectPilotActivePerksSEH(pilot, activeBuf, 64, activeCount);
    for (int i = 0; i < passiveCount; ++i) {
        if (passiveBuf[i][0] != '\0') {
            outPassivePerks.emplace_back(passiveBuf[i]);
        }
    }
    for (int i = 0; i < activeCount; ++i) {
        if (activeBuf[i][0] != '\0') {
            outActivePerks.emplace_back(activeBuf[i]);
        }
    }
    return true;
}

bool ReadShipHullAndPilot(void* ship, std::string& outHull, std::string& outPilotId) {
    outHull.clear();
    outPilotId.clear();
    if (!ship || !IsShipCarcassSEH(ship)) {
        return false;
    }
    char hullBuf[128] = {};
    ReadShipHullTemplateSEH(ship, hullBuf, sizeof(hullBuf));
    outHull = hullBuf;

    void* pilot = ShipGetPilotSEH(ship);
    if (pilot) {
        char pilotBuf[128] = {};
        ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(pilot) + 0x9C, pilotBuf, sizeof(pilotBuf));
        outPilotId = pilotBuf;
    }
    return true;
}

bool ApplyShipPilotXp(void* ship, float xp) {
    if (!ship || !std::isfinite(xp) || xp < 0.0f || !IsShipCarcassSEH(ship)) {
        return false;
    }
    void* pilot = ShipGetPilotSEH(ship);
    if (!pilot) {
        return false;
    }
    return WritePilotExperienceSEH(pilot, xp);
}

bool GrantShipPilotPerk(void* ship, const char* perkName, bool isActive) {
    if (!ship || !perkName || perkName[0] == '\0' || !IsShipCarcassSEH(ship)) {
        return false;
    }
    void* pilot = ShipGetPilotSEH(ship);
    if (!pilot) {
        return false;
    }
    return isActive ? GrantActivePerkSEH(pilot, perkName) : GrantPassivePerkSEH(pilot, perkName);
}

bool LearnPilotPerkSEH(void* pilot, const char* perkName) {
    if (!pilot || !perkName || perkName[0] == '\0') return false;
    __try {
        alignas(4) uint8_t nameStr[36] = {};
        reinterpret_cast<FnStrCtor>(kAddrEngineStr36Ctor)(nameStr, perkName);
        const int ok = reinterpret_cast<FnPilotLearnPerk>(kAddrPilotLearnPerk)(pilot, nameStr);
        reinterpret_cast<FnStrDtor>(kAddrEngineStr36Dtor)(nameStr);
        return ok != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool UnlearnPilotPerkSEH(void* pilot, const char* perkName, int32_t refundOverride) {
    if (!pilot || !perkName || perkName[0] == '\0') return false;
    __try {
        alignas(4) uint8_t nameStr[36] = {};
        reinterpret_cast<FnStrCtor>(kAddrEngineStr36Ctor)(nameStr, perkName);
        const int ok = reinterpret_cast<FnPilotUnlearnPerk>(kAddrPilotUnlearnPerk)(pilot, nameStr, refundOverride);
        reinterpret_cast<FnStrDtor>(kAddrEngineStr36Dtor)(nameStr);
        return ok != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool LearnShipPilotPerk(void* ship, const char* perkName) {
    if (!ship || !perkName || perkName[0] == '\0' || !IsShipCarcassSEH(ship)) {
        return false;
    }
    void* pilot = ShipGetPilotSEH(ship);
    if (!pilot) {
        return false;
    }
    return LearnPilotPerkSEH(pilot, perkName);
}

bool UnlearnShipPilotPerk(void* ship, const char* perkName, int32_t refundOverride) {
    if (!ship || !perkName || perkName[0] == '\0' || !IsShipCarcassSEH(ship)) {
        return false;
    }
    void* pilot = ShipGetPilotSEH(ship);
    if (!pilot) {
        return false;
    }
    return UnlearnPilotPerkSEH(pilot, perkName, refundOverride);
}

} // namespace swmp::FleetTransfer
