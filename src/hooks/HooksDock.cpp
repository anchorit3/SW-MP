#include "MpHooksInternal.h"
#include "FleetTransfer.h"
#include "../core/Logger.h"
#include "../core/TextEncoding.h"
#include "../game/HangarCatalog.h"
#include "../net/MpSession.h"
#include "../net/ShopSync.h"

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace swmp::hooks_detail {

void* ReadBigShipHangarSEH(void* bigShip) {
    __try {
        if (!bigShip) return nullptr;
        return *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(bigShip) + 0xF5C);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* HangarGetShipSEH(void* hangar, int32_t slotIdx) {
    __try {
        if (!hangar) return nullptr;
        auto fnGetShip = reinterpret_cast<FnHangarGetShip>(kAddrHangarGetShip);
        return fnGetShip(hangar, slotIdx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int32_t HangarFindShipSlotSEH(void* hangar, void* ship) {
    __try {
        if (!hangar || !ship) return -1;
        auto fnFind = reinterpret_cast<FnHangarFindShipSlot>(kAddrHangarFindShipSlot);
        return fnFind(hangar, ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

void ResetLaunchControllerBayLockSEH(void* hangar, bool zeroLaunchTimer) {
    __try {
        if (!hangar) return;
        void* launchCtrl = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(hangar) + 0x78);
        if (!launchCtrl) return;
        auto* lcBytes = reinterpret_cast<uint8_t*>(launchCtrl);
        *reinterpret_cast<uint32_t*>(lcBytes + 0x34) = *reinterpret_cast<const uint32_t*>(kAddrInvalidEntityId);
        if (zeroLaunchTimer) {
            *reinterpret_cast<float*>(lcBytes + 0x30) = 0.0f;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int __cdecl LuaCb_DockShopYes(void*) {
    g_pendingDockAction.store(1, std::memory_order_release);
    return 0;
}

int __cdecl LuaCb_DockShopNo(void*) {
    g_pendingDockAction.store(2, std::memory_order_release);
    return 0;
}

int __cdecl LuaCb_ReturnToLobby(void*) {
    g_returnToLobbyRequested.store(true, std::memory_order_release);
    return 0;
}

void EnsureDockLuaCallbacksRegisteredSEH() {
    __try {
        void* L = *reinterpret_cast<void* const*>(kAddrLuaState);
        if (!L || L == g_registeredLuaState) return;
        auto fnReg = reinterpret_cast<FnRegisterLuaGlobal>(kAddrRegisterLuaGlobal);
        fnReg("MP_NativeDockYes", &LuaCb_DockShopYes);
        fnReg("MP_NativeDockNo", &LuaCb_DockShopNo);
        if (!g_autoBootEnabled) fnReg("MP_ReturnToLobby", &LuaCb_ReturnToLobby);
        g_registeredLuaState = L;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int __fastcall Hook_SetCurrentTradeStation(void* ecx, void*, void* stationCarcass) {
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) &&
        g_dockedAtShopStation.load(std::memory_order_acquire)) {
        void* shop = FindCarcassByExactNameSEH("MP_SHOP_STATION");
        if (shop) {
            stationCarcass = shop;
        }
    }
    return g_origSetCurrentTradeStation(ecx, stationCarcass);
}

int32_t __fastcall Hook_HangarPlaceShip(void* ecx, void*, void* fighterShip, int32_t flag) {
    if (!g_applyingRemoteDock && fighterShip) {
        const bool arenaMode = MpSession::IsArenaModeActive();
        uint32_t shipNetId = 0u;
        const bool hasNetId = TryReadCarcassNetIdNoBodyCheckSEH(
            reinterpret_cast<uintptr_t>(fighterShip), arenaMode, shipNetId);

        if (MpSession::IsClientSyncActive()) {
            // Client must not autonomously complete docking before Host;
            // Host streams bDocked = true and Client docks deterministically via ForceDockShipNative.
            if (!arenaMode || (hasNetId && shipNetId != 0u)) {
                return 0;
            }
        } else if (MpSession::IsHostSyncActive() && arenaMode && hasNetId && IsFleet2NetId(shipNetId)) {
            // Engine physical dock completion (0x004C7D47) hardcodes Player 1's PLAYER_MOTHERSHIP hangar.
            // Redirect Fleet 2 fighters into Player 2's Mothership (#2001) hangar instead.
            void* p2Base = FindCarcassByNetIdNoBodyCheckSEH(2001u);
            void* p2Hangar = ReadBigShipHangarSEH(p2Base);
            if (p2Hangar) {
                ecx = p2Hangar;
                MP_LOG_INFO("[DOCK] Host placed Fleet2 ship #%u into Mothership #2001 hangar", shipNetId);
            }
        }
    }
    return g_origHangarPlaceShip(ecx, fighterShip, flag);
}

int32_t __fastcall Hook_HangarLaunchShip(void* ecx, void*, int32_t slotIdx) {
    if (!g_applyingRemoteDock && MpSession::IsClientSyncActive()) {
        const bool arenaMode = MpSession::IsArenaModeActive();
        void* ship = HangarGetShipSEH(ecx, slotIdx);
        uint32_t shipNetId = 0u;
        const bool hasNetId = ship && TryReadCarcassNetIdNoBodyCheckSEH(
            reinterpret_cast<uintptr_t>(ship), arenaMode, shipNetId);
        if (hasNetId && (!arenaMode || IsFleet2NetId(shipNetId))) {
            const float zero[3] = { 0.0f, 0.0f, 0.0f };
            MpSession::OnLocalClientOrder(
                OrderType::Undock, shipNetId, IsFleet2NetId(shipNetId) ? 2001u : 1001u, zero, 0u);
            return 1;
        }
    }
    return g_origHangarLaunchShip(ecx, slotIdx);
}

void DeselectShipSEH(void* ship) {
    __try {
        if (!ship) return;
        uint8_t* root = *reinterpret_cast<uint8_t* const*>(kAddrGlobalRoot);
        void* selMgr = root ? *reinterpret_cast<void* const*>(root + 0x04) : nullptr;
        if (!selMgr) return;
        reinterpret_cast<FnDeselectShip>(kAddrDeselectShip)(selMgr, ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void EmitFlightDockEventSEH(void* ship) {
    __try {
        if (!ship) return;
        void* flight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight)(ship);
        if (!flight) return;
        const uint32_t shipEntityId = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(ship) + 0x94);
        void* eventBus = reinterpret_cast<uint8_t*>(flight) + 0xA0;
        void** vtbl = *reinterpret_cast<void***>(eventBus);
        if (!vtbl || !vtbl[3]) return;
        const uint32_t ev[4] = { 5u, 0u, shipEntityId, 1u };
        reinterpret_cast<FnEventBusEmit>(vtbl[3])(eventBus, ev);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool CollectShipModulesSEH(void* ship, std::vector<std::string>& outModules) {
    __try {
        if (!ship) return false;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);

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
                const char* xmlName = fnCstr(reinterpret_cast<const uint8_t*>(mod) + 0x9C);
                if (xmlName && xmlName[0] && std::strlen(xmlName) < 32u) {
                    outModules.emplace_back(xmlName);
                    if (outModules.size() >= kMaxSyncedModulesPerShip) {
                        return true;
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteShipModulesSEH(void* ship, const std::vector<std::string>& modules) {
    __try {
        if (!ship) return false;
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnSlotGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        auto fnUnmount = reinterpret_cast<FnShipUnmountModule>(kAddrShipUnmountModule);
        auto fnGetFactory = reinterpret_cast<FnGetModuleFactory>(kAddrGetModuleFactory);
        auto fnCreateMod = reinterpret_cast<FnCreateModule>(kAddrCreateModule);
        auto fnMount = reinterpret_cast<FnShipMountModule>(kAddrShipMountModule);

        void* mountedPtrs[kMaxSyncedModulesPerShip * 2] = {};
        size_t mountedCount = 0;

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
                if (mod && mountedCount < (sizeof(mountedPtrs) / sizeof(mountedPtrs[0]))) {
                    mountedPtrs[mountedCount++] = mod;
                }
            }
        }

        for (size_t i = 0; i < mountedCount; ++i) {
            fnUnmount(ship, mountedPtrs[i]);
        }

        void* factory = fnGetFactory();
        if (!factory) return false;
        for (const auto& name : modules) {
            if (name.empty()) continue;
            void* mod = fnCreateMod(factory, name.c_str());
            if (mod) {
                fnMount(ship, mod, 0, 1);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string EscapeLuaStr(const std::string& s) {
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

bool SetCarcassNameSEH(void* carcass, const char* name) {
    if (!carcass || !name || !name[0]) return false;
    __try {
        void** vtbl = *reinterpret_cast<void***>(carcass);
        if (!vtbl || !vtbl[8]) return false;
        reinterpret_cast<FnCarcassSetName>(vtbl[8])(carcass, name);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void AssignPilotSEH(void* ship, void* pilot) {
    if (!ship) return;
    __try {
        reinterpret_cast<FnShipAssignPilot>(kAddrShipAssignPilot)(ship, pilot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ClearHangarSlotForShipSEH(void* baseShip, void* fighterShip) {
    if (!baseShip || !fighterShip) return;
    __try {
        void* hangar = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(baseShip) + 0xF5C);
        if (!hangar) return;
        const int32_t slotIdx = HangarFindShipSlotSEH(hangar, fighterShip);
        if (slotIdx < 0) return;
        const int32_t cap = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(hangar) + 0x70);
        void** slots = *reinterpret_cast<void***>(reinterpret_cast<uint8_t*>(hangar) + 0x7C);
        if (!slots || slotIdx >= cap) return;
        void* oldRef = slots[slotIdx];
        if (oldRef) {
            reinterpret_cast<FnRefCountRelease>(kAddrRefCountRelease)(reinterpret_cast<uint8_t*>(oldRef) + 0x1C);
            slots[slotIdx] = nullptr;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool IsPilotSidePlayerSEH(void* pilot) {
    if (!pilot) return false;
    __try {
        const void* sideStr = reinterpret_cast<FnPilotGetSideName>(kAddrPilotGetSideName)(pilot);
        if (!sideStr) return false;
        const char* cstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(sideStr);
        return cstr && _stricmp(cstr, "Player") == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CheckXmlObjIsTypeSEH(void* obj, uint32_t typeId) {
    if (!obj) return false;
    __try {
        void* iface = reinterpret_cast<uint8_t*>(obj) + 0x04;
        using FnIsType = int(__thiscall*)(void*, uint32_t);
        void** vtbl = *reinterpret_cast<void***>(iface);
        if (!vtbl || !vtbl[1]) return false;
        return reinterpret_cast<FnIsType>(vtbl[1])(iface, typeId) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindLivePilotByIdSEH(const char* targetPilotId, bool fleet1) {
    if (!targetPilotId || !targetPilotId[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        __try {
            if (carcass && !ReadIsDeadSEH(reinterpret_cast<void*>(carcass)) && IsShipCarcassSEH(carcass)) {
                uint32_t netId = 0u;
                const bool hasId = TryReadCarcassNetIdNoBodyCheckSEH(carcass, true, netId);
                const bool matchesFleet = hasId && (fleet1 ? IsFleet1NetId(netId) : IsFleet2NetId(netId));
                if (matchesFleet) {
                    void* pilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot)(reinterpret_cast<void*>(carcass));
                    if (pilot) {
                        const char* pid = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(reinterpret_cast<const uint8_t*>(pilot) + 0x9C);
                        if (pid && _stricmp(pid, targetPilotId) == 0) {
                            return pilot;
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

struct RawStockSlot {
    char    name[64];
    int32_t unitCount;
    bool    isShip;
};

int CollectStationStockRawSEH(void* station, RawStockSlot* outSlots, int maxSlots) {
    if (!station || !outSlots || maxSlots <= 0) return 0;
    int total = 0;
    __try {
        void* inv = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(station) + 0xEE0);
        if (!inv) return 0;
        auto* invBytes = reinterpret_cast<uint8_t*>(inv);
        void* slotsList = invBytes + 0x3C;
        const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(invBytes + 0x44), 0, 512);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);

        for (int32_t i = 0; i < slotCount && total < maxSlots; ++i) {
            fnSeek(slotsList, i);
            void* node = *reinterpret_cast<void**>(invBytes + 0x48);
            void* slot = node ? *reinterpret_cast<void**>(node) : nullptr;
            if (!slot) continue;

            void* itemObj = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(slot) + 0x3C);
            if (!itemObj) continue;
            if (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x20) != 0) {
                continue;
            }
            const int32_t rawCount = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(slot) + 0x70);
            if (rawCount <= 0) continue;

            const bool isShip = IsShipCarcassSEH(reinterpret_cast<uintptr_t>(itemObj)) || CheckXmlObjIsTypeSEH(itemObj, 2u);
            const char* name = fnCstr(reinterpret_cast<const uint8_t*>(itemObj) + 0x9C);
            if (!name || !name[0]) continue;

            int32_t unitCount = rawCount;
            if (!isShip && CheckXmlObjIsTypeSEH(itemObj, 0x15u)) {
                const int32_t ps = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x7A0);
                if (ps > 1 && ps <= 1000) {
                    unitCount = (std::max)(1, rawCount / ps);
                }
            }
            std::strncpy(outSlots[total].name, name, sizeof(outSlots[total].name) - 1);
            outSlots[total].name[sizeof(outSlots[total].name) - 1] = '\0';
            outSlots[total].unitCount = unitCount;
            outSlots[total].isShip = isShip;
            ++total;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return total;
}

bool ApplyStationStockDeltaEntrySEH(void* station, const char* name, int32_t countDelta, bool isShip) {
    if (!station || !name || !name[0] || countDelta == 0) return false;
    __try {
        void* inv = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(station) + 0xEE0);
        if (!inv) return false;
        if (countDelta > 0) {
            auto fnAdd = reinterpret_cast<FnInventoryAdd>(isShip ? kAddrInventoryAddShip : kAddrInventoryAddModule);
            return fnAdd(inv, name, countDelta) != 0;
        }
        auto* invBytes = reinterpret_cast<uint8_t*>(inv);
        void* slotsList = invBytes + 0x3C;
        const int32_t slotCount = std::clamp(*reinterpret_cast<const int32_t*>(invBytes + 0x44), 0, 512);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnCstr = reinterpret_cast<FnStrCstr>(kAddrStrCstr);

        int32_t remainingUnits = -countDelta;
        for (int32_t i = slotCount - 1; i >= 0 && remainingUnits > 0; --i) {
            fnSeek(slotsList, i);
            void* node = *reinterpret_cast<void**>(invBytes + 0x48);
            void* slot = node ? *reinterpret_cast<void**>(node) : nullptr;
            if (!slot) continue;
            void* itemObj = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(slot) + 0x3C);
            if (!itemObj) continue;
            if (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x20) != 0) {
                continue;
            }
            const bool slotIsShip = IsShipCarcassSEH(reinterpret_cast<uintptr_t>(itemObj)) || CheckXmlObjIsTypeSEH(itemObj, 2u);
            if (slotIsShip != isShip) continue;
            const char* slotName = fnCstr(reinterpret_cast<const uint8_t*>(itemObj) + 0x9C);
            if (!slotName || _stricmp(slotName, name) != 0) continue;

            int32_t packSize = 1;
            if (!slotIsShip && CheckXmlObjIsTypeSEH(itemObj, 0x15u)) {
                const int32_t ps = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(itemObj) + 0x7A0);
                if (ps > 1 && ps <= 1000) packSize = ps;
            }
            int32_t* curRawPtr = reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(slot) + 0x70);
            const int32_t curRaw = *curRawPtr;
            const int32_t removeRaw = remainingUnits * packSize;
            if (curRaw <= removeRaw) {
                const int32_t removedUnits = (packSize > 1) ? (std::max)(1, curRaw / packSize) : curRaw;
                remainingUnits -= removedUnits;
                reinterpret_cast<FnInventoryListEraseSlot>(kAddrInventoryListEraseSlot)(slotsList, slot);
                *reinterpret_cast<int32_t*>(invBytes + 0x54) = -1;
            } else {
                *curRawPtr = curRaw - removeRaw;
                remainingUnits = 0;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::vector<StationStockItem> CollectStationStockInternal() {
    std::vector<StationStockItem> out;
    void* station = FindCarcassByExactNameSEH("MP_SHOP_STATION");
    if (!station) return out;
    RawStockSlot raw[256] = {};
    const int n = CollectStationStockRawSEH(station, raw, 256);
    out.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        out.push_back({ raw[i].name, raw[i].unitCount, raw[i].isShip });
    }
    return out;
}

void* TryReadShipPilotPtrSEH(void* ship) {
    if (!ship) return nullptr;
    __try {
        return reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot)(ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

bool MpHooks::ForceDockShipNative(uint32_t shipNetId, void* ship, bool silent) {
    if (!ship || !g_origHangarPlaceShip || IsShipDockedSEH(ship)) {
        return false;
    }
    const uint32_t baseNetId = IsFleet1NetId(shipNetId) ? 1001u
                             : (IsFleet2NetId(shipNetId) ? 2001u : 0u);
    if (baseNetId == 0u) return false;
    void* baseShip = FindCarcassByNetIdNoBodyCheckSEH(baseNetId);
    void* hangar = ReadBigShipHangarSEH(baseShip);
    if (!hangar) return false;

    DeselectShipSEH(ship);
    g_applyingRemoteDock = true;
    const int32_t res = g_origHangarPlaceShip(hangar, ship, silent ? 1 : 0);
    g_applyingRemoteDock = false;
    ResetLaunchControllerBayLockSEH(hangar, false);
    if (res != 0) {
        EmitFlightDockEventSEH(ship);
    }
    return res != 0;
}

bool MpHooks::ForceUndockShipNative(uint32_t shipNetId, void* ship) {
    if (!ship || !g_origHangarLaunchShip) {
        return false;
    }
    const uint32_t baseNetId = IsFleet1NetId(shipNetId) ? 1001u
                             : (IsFleet2NetId(shipNetId) ? 2001u : 0u);
    if (baseNetId == 0u) return false;
    void* baseShip = FindCarcassByNetIdNoBodyCheckSEH(baseNetId);
    void* hangar = ReadBigShipHangarSEH(baseShip);
    if (!hangar) return false;

    const int32_t slotIdx = HangarFindShipSlotSEH(hangar, ship);
    if (slotIdx < 0) return false;

    ResetLaunchControllerBayLockSEH(hangar, true);
    g_applyingRemoteDock = true;
    const int32_t res = g_origHangarLaunchShip(hangar, slotIdx);
    g_applyingRemoteDock = false;
    return res != 0;
}

void MpHooks::SetPlayerCreditsNative(uint32_t credits) {
    char lua[96] = {};
    std::snprintf(lua, sizeof(lua), "if SetPlayerCredits then SetPlayerCredits(%u) end\n", credits);
    RunLuaString(lua);
}

void MpHooks::AddPlayerCreditsNative(int32_t delta) {
    if (delta == 0) return;
    char lua[96] = {};
    if (delta > 0) {
        std::snprintf(lua, sizeof(lua), "if AddPlayerCredits then AddPlayerCredits(%d) end\n", delta);
    } else {
        std::snprintf(lua, sizeof(lua), "if SubPlayerCredits then SubPlayerCredits(%d) end\n", -delta);
    }
    RunLuaString(lua);
}

void MpHooks::ResetDockingStationState() {
    g_baseHangarOpen.store(false, std::memory_order_release);
    g_dockedAtShopStation.store(false, std::memory_order_release);
    g_dockPromptActive.store(false, std::memory_order_release);
    g_dockPromptSuppressedUntilExit.store(false, std::memory_order_release);
    g_pendingDockAction.store(0, std::memory_order_release);
    g_activeBaseWindow2 = nullptr;
    g_localPilotToNetId.clear();
    g_preTradeStationStock.clear();
}

bool MpHooks::CollectShipModules(uint32_t shipNetId, std::vector<std::string>& outModules) {
    outModules.clear();
    void* ship = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!ship || ReadIsDeadSEH(ship) || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) {
        return false;
    }
    return CollectShipModulesSEH(ship, outModules);
}

bool MpHooks::ApplyRemoteShipModules(uint32_t shipNetId, const std::vector<std::string>& modules) {
    std::vector<std::string> current;
    if (!CollectShipModules(shipNetId, current)) {
        return false;
    }
    std::vector<std::string> sortedCur = current;
    std::vector<std::string> sortedNew = modules;
    std::sort(sortedCur.begin(), sortedCur.end());
    std::sort(sortedNew.begin(), sortedNew.end());
    if (sortedCur == sortedNew) {
        return true;
    }

    void* ship = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!ship) return false;
    const bool ok = ApplyRemoteShipModulesSEH(ship, modules);
    if (ok) {
        MP_LOG_INFO("[LOADOUT] Synced %zu modules onto Ship #%u", modules.size(), shipNetId);
    }
    return ok;
}

void MpHooks::ReconcileLocalHangarShips(bool isHost) {
    const uint32_t baseNetId = isHost ? 1001u : 2001u;
    void* myBase = FindCarcassByNetIdNoBodyCheckSEH(baseNetId);
    std::vector<HangarShipRecord> records;
    std::unordered_set<void*> seen;

    auto addCandidate = [&](void* ship, bool isDocked) {
        if (!ship || ship == myBase || ReadIsDeadSEH(ship) || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) {
            return;
        }
        if (!seen.insert(ship).second) return;
        std::string hull;
        std::string pilotId;
        if (!FleetTransfer::ReadShipHullAndPilot(ship, hull, pilotId)) return;
        uint32_t existingNetId = 0u;
        TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), true, existingNetId);
        records.push_back({ ship, existingNetId, std::move(hull), std::move(pilotId), isDocked });
    };

    if (myBase) {
        void* hangar = ReadBigShipHangarSEH(myBase);
        if (hangar) {
            for (int32_t slot = 0; slot < 16; ++slot) {
                addCandidate(HangarGetShipSEH(hangar, slot), true);
            }
        }
    }

    uintptr_t node = GetCarcassListHeadSEH();
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        if (carcass && reinterpret_cast<void*>(carcass) != myBase &&
            !ReadIsDeadSEH(reinterpret_cast<void*>(carcass)) && IsShipCarcassSEH(carcass)) {
            void* pilot = TryReadShipPilotPtrSEH(reinterpret_cast<void*>(carcass));
            if (IsPilotSidePlayerSEH(pilot)) {
                addCandidate(reinterpret_cast<void*>(carcass), IsShipDockedSEH(reinterpret_cast<void*>(carcass)));
            }
        }
        node = nextNode;
        ++guard;
    }

    const auto actions = ReconcileHangarNetIds(baseNetId, records, g_localPilotToNetId);
    for (const auto& act : actions) {
        if (act.clearStaleTag) {
            char emptyName[32] = {};
            std::snprintf(emptyName, sizeof(emptyName), "MP_EMPTY_%u", act.assignedNetId);
            SetCarcassNameSEH(act.ship, emptyName);
        } else if (act.renameToNetId && act.assignedNetId != 0u) {
            char newName[32] = {};
            std::snprintf(newName, sizeof(newName), "MP_%u", act.assignedNetId);
            if (SetCarcassNameSEH(act.ship, newName)) {
                if (!act.hullTemplate.empty()) {
                    FleetTransfer::RegisterRuntimeHullTemplate(newName, act.hullTemplate.c_str());
                }
                MP_LOG_INFO("[HANGAR] Adopted fighter hull '%s' (pilot='%s') -> %s",
                            act.hullTemplate.c_str(), act.pilotId.c_str(), newName);
            }
        }
    }
}

bool MpHooks::CollectShipLoadout(uint32_t shipNetId, std::string& outHull, std::string& outPilotId,
                                 bool& outDocked, std::vector<std::string>& outModules) {
    outHull.clear();
    outPilotId.clear();
    outDocked = false;
    outModules.clear();
    void* ship = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!ship || ReadIsDeadSEH(ship) || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) {
        return false;
    }
    if (!FleetTransfer::ReadShipHullAndPilot(ship, outHull, outPilotId)) {
        return false;
    }
    outDocked = IsShipDockedSEH(ship);
    return CollectShipModulesSEH(ship, outModules);
}

bool MpHooks::ApplyRemoteShipLoadout(uint32_t shipNetId, const std::string& hullTemplate,
                                     const std::string& pilotId, bool isDocked, bool removed,
                                     const std::vector<std::string>& modules) {
    if (IsBaseMothershipNetId(shipNetId)) {
        return ApplyRemoteShipModules(shipNetId, modules);
    }

    const uint32_t partnerBaseId = IsFleet1NetId(shipNetId) ? 1001u : 2001u;
    void* partnerBase = FindCarcassByNetIdNoBodyCheckSEH(partnerBaseId);
    void* existing = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);

    if (removed) {
        if (existing && !ReadIsDeadSEH(existing)) {
            AssignPilotSEH(existing, nullptr);
            if (partnerBase) {
                ClearHangarSlotForShipSEH(partnerBase, existing);
            }
            char removedName[32] = {};
            std::snprintf(removedName, sizeof(removedName), "MP_REMOVED_%u", shipNetId);
            SetCarcassNameSEH(existing, removedName);
            g_applyingRemoteDeath = true;
            KillShipNative(existing);
            g_applyingRemoteDeath = false;
            MP_LOG_INFO("[LOADOUT] Removed remote Ship #%u", shipNetId);
        }
        return true;
    }

    std::string curHull;
    std::string curPilot;
    if (existing && !ReadIsDeadSEH(existing)) {
        FleetTransfer::ReadShipHullAndPilot(existing, curHull, curPilot);
    }

    const bool isFleet1 = IsFleet1NetId(shipNetId);
    const bool sameHull = existing && !ReadIsDeadSEH(existing) &&
                          (hullTemplate.empty() || (!curHull.empty() && _stricmp(curHull.c_str(), hullTemplate.c_str()) == 0));
    if (sameHull) {
        if (!pilotId.empty() && _stricmp(curPilot.c_str(), pilotId.c_str()) != 0) {
            void* pilotPtr = FindLivePilotByIdSEH(pilotId.c_str(), isFleet1);
            if (pilotPtr) {
                AssignPilotSEH(existing, pilotPtr);
            }
        }
        return ApplyRemoteShipModules(shipNetId, modules);
    }

    if (hullTemplate.empty()) {
        return false;
    }

    void* savedPilotPtr = !pilotId.empty() ? FindLivePilotByIdSEH(pilotId.c_str(), isFleet1) : nullptr;
    if (existing && !ReadIsDeadSEH(existing)) {
        AssignPilotSEH(existing, nullptr);
        if (partnerBase) {
            ClearHangarSlotForShipSEH(partnerBase, existing);
        }
        char replacedName[32] = {};
        std::snprintf(replacedName, sizeof(replacedName), "MP_REPLACED_%u", shipNetId);
        SetCarcassNameSEH(existing, replacedName);
        g_applyingRemoteDeath = true;
        KillShipNative(existing);
        g_applyingRemoteDeath = false;
    }

    const char* pilotsVar = isFleet1 ? "mp_pilots1" : "mp_pilots2";
    const std::string hullEsc = EscapeLuaStr(hullTemplate);
    const std::string pilotEsc = EscapeLuaStr(pilotId);
    char lua[2048] = {};
    std::snprintf(
        lua, sizeof(lua),
        "do\n"
        "  mp_sync_ship = nil\n"
        "  local grp = %s\n"
        "  local ms = %s\n"
        "  if grp and ms then\n"
        "    local pos = ms:GetPosition()\n"
        "    local s = CreateCarcass(\"%s\", pos + Vector3(0, 0, 28), Vector3(0, 0, 1))\n"
        "    if s then\n"
        "      s:SetName(\"MP_%u\")\n"
        "      mp_sync_ship = s\n"
        "      local flt = grp:CreateFlight(\"MP_SYNC_%u\")\n"
        "      if flt then flt:AddShip(s) end\n"
        "      local pl = %s and %s[\"%s\"] or nil\n"
        "      if pl then s:AssignPilot(pl) end\n"
        "      if mp_ships and mp_ship_count then mp_ship_count = mp_ship_count + 1; mp_ships[mp_ship_count] = s end\n"
        "    end\n"
        "  end\n"
        "end\n",
        isFleet1 ? "mp_grp1" : "mp_grp2",
        isFleet1 ? "mp_base1" : "mp_base2",
        hullEsc.c_str(),
        shipNetId,
        shipNetId,
        pilotsVar, pilotsVar,
        pilotEsc.c_str());

    g_applyingRemoteDeath = true;
    g_applyingRemoteFlight = true;
    g_applyingRemoteDock = true;
    RunLuaString(lua);
    g_applyingRemoteDock = false;
    g_applyingRemoteFlight = false;
    g_applyingRemoteDeath = false;

    void* newShip = FindCarcassByNetIdNoBodyCheckSEH(shipNetId);
    if (!newShip) {
        RunLuaString("mp_sync_ship = nil\n");
        MP_LOG_ERROR("[LOADOUT] Failed to spawn remote hull '%s' for Ship #%u", hullTemplate.c_str(), shipNetId);
        return false;
    }

    char tagBuf[32] = {};
    std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", shipNetId);
    FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, hullTemplate.c_str());

    if (!pilotId.empty()) {
        std::string assignedHull, assignedPilot;
        FleetTransfer::ReadShipHullAndPilot(newShip, assignedHull, assignedPilot);
        if (assignedPilot.empty()) {
            if (savedPilotPtr) {
                AssignPilotSEH(newShip, savedPilotPtr);
            } else {
                char pLua[512] = {};
                std::snprintf(
                    pLua, sizeof(pLua),
                    "do local pl = CreatePilot(\"%s\"); if mp_sync_ship and pl then if %s then %s[\"%s\"] = pl end; mp_sync_ship:AssignPilot(pl) end end\n",
                    pilotEsc.c_str(), pilotsVar, pilotsVar, pilotEsc.c_str());
                RunLuaString(pLua);
            }
        }
    }
    RunLuaString("mp_sync_ship = nil\n");

    ApplyRemoteShipModulesSEH(newShip, modules);
    if (isDocked && !IsShipDockedSEH(newShip)) {
        MpHooks::ForceDockShipNative(shipNetId, newShip, true);
    }
    MP_LOG_INFO("[LOADOUT] Replaced/spawned Ship #%u hull='%s' pilot='%s' docked=%d mods=%zu",
                shipNetId, hullTemplate.c_str(), pilotId.c_str(), isDocked ? 1 : 0, modules.size());
    return true;
}

void MpHooks::SnapshotStationStock() {
    g_preTradeStationStock = CollectStationStockInternal();
}

std::vector<StationStockDelta> MpHooks::ConsumeLocalShopStockDeltas() {
    if (g_preTradeStationStock.empty()) {
        return {};
    }
    const auto after = CollectStationStockInternal();
    const auto deltas = ComputeStationStockDelta(g_preTradeStationStock, after);
    g_preTradeStationStock.clear();
    return deltas;
}

bool MpHooks::ApplyRemoteStationStockDelta(const std::vector<StationStockDelta>& deltas) {
    if (deltas.empty()) return true;
    void* station = FindCarcassByExactNameSEH("MP_SHOP_STATION");
    if (!station) return false;
    const bool rebaseSnapshot = !g_preTradeStationStock.empty();
    const std::vector<StationStockItem> before = rebaseSnapshot ? CollectStationStockInternal() : std::vector<StationStockItem>{};
    bool ok = true;
    for (const auto& d : deltas) {
        ok &= ApplyStationStockDeltaEntrySEH(station, d.name.c_str(), d.countDelta, d.isShip);
    }
    if (rebaseSnapshot) {
        const auto after = CollectStationStockInternal();
        const auto applied = ComputeStationStockDelta(before, after);
        ApplyDeltaToStockSnapshot(g_preTradeStationStock, applied);
    }
    if (ok) {
        MP_LOG_INFO("[SHOP] Applied %zu station stock delta(s) from partner", deltas.size());
    }
    return ok;
}

} // namespace swmp
