#include "MpHooksInternal.h"
#include "../core/Logger.h"
#include "../net/MpSession.h"

#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_set>

namespace swmp::hooks_detail {

bool IsPlayerUiOrderRetAddr(uintptr_t retAddr) {
    return retAddr == kRetUiMove ||
           retAddr == kRetUiMoveToObject ||
           retAddr == kRetUiAttack ||
           retAddr == kRetUiAttackMissile ||
           retAddr == kRetUiEscort ||
           retAddr == kRetUiDock ||
           retAddr == kRetUiComeToPortal ||
           retAddr == kRetUiStop ||
           retAddr == kRetUiRoundPatrol;
}

bool IsFlightBroadcastRetAddr(uintptr_t retAddr) {
    return retAddr == kRetFlightBroadcastSkipLeader ||
           retAddr == kRetFlightBroadcastAll;
}

bool IsFleet2AllowedInternalRetAddr(uintptr_t retAddr) {
    return retAddr == kRetPlaceToHangarNotify ||
           retAddr == kRetFlightFormationMove ||
           retAddr == kRetLaunchExitMove ||
           retAddr == kRetFlightTaskSwitch ||
           retAddr == kRetFlightBroadcastSkipLeader ||
           retAddr == kRetFlightBroadcastAll ||
           retAddr == kRetWingmanForwardToLeader ||
           retAddr == kRetShipAiInternal1 ||
           retAddr == kRetShipAiInternal2 ||
           retAddr == kRetShipAiInternal3 ||
           retAddr == kRetShipAiInternal4 ||
           retAddr == kRetShipAiInternal5 ||
           retAddr == kRetShipAiInternal6 ||
           retAddr == kRetShipAiInternal7 ||
           retAddr == kRetShipCollideNotify ||
           retAddr == kRetGroupRelationNotify ||
           retAddr == kRetWeaponReact1 ||
           retAddr == kRetWeaponReact2 ||
           retAddr == kRetWeaponReact3 ||
           retAddr == kRetWeaponReact4 ||
           retAddr == kRetWeaponReact5 ||
           retAddr == kRetWeaponReact6 ||
           retAddr == kRetWingmanSplitDock;
}

bool IsClientTacticalBroadcastCmdVtbl(uint32_t vtbl) {
    return vtbl == kVtblCmdDock ||
           vtbl == kVtblCmdDockWingman ||
           vtbl == kVtblCmdComeToPortal ||
           vtbl == kVtblCmdRoundPatrol ||
           vtbl == kVtblCmdStop ||
           vtbl == kVtblCmdMove ||
           vtbl == kVtblCmdAttack ||
           vtbl == kVtblCmdAttackMissle ||
           vtbl == kVtblCmdEscort;
}

void* FindPortalTargetByPosSEH(const float targetPos[3], float maxDist) {
    const float maxDistSq = maxDist * maxDist;
    uintptr_t node = GetCarcassListHeadSEH();
    void* bestPortal = nullptr;
    float bestPortalDistSq = maxDistSq;
    void* bestFallback = nullptr;
    float bestFallbackDistSq = maxDistSq;
    uint32_t guard = 0;
    while (node && guard < 4096u) {
        uintptr_t carcass = 0, nextNode = 0;
        if (!TryStepCarcassNodeSEH(node, carcass, nextNode)) break;
        bool skip = false;
        uint32_t vtbl = 0;
        __try {
            skip = (*reinterpret_cast<const uint32_t*>(carcass + 0x20) != 0u);
            vtbl = *reinterpret_cast<const uint32_t*>(carcass);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            skip = true;
        }
        if (!skip) {
            float pos[3] = { 0.0f, 0.0f, 0.0f };
            if (TryReadCarcassPosSEH(carcass, pos)) {
                const float dx = pos[0] - targetPos[0];
                const float dy = pos[1] - targetPos[1];
                const float dz = pos[2] - targetPos[2];
                const float distSq = dx * dx + dy * dy + dz * dz;
                if (distSq <= maxDistSq) {
                    if (vtbl == kVtblPortal) {
                        if (!bestPortal || distSq < bestPortalDistSq) {
                            bestPortal = reinterpret_cast<void*>(carcass);
                            bestPortalDistSq = distSq;
                        }
                    } else if (!IsShipCarcassSEH(carcass)) {
                        if (!bestFallback || distSq < bestFallbackDistSq) {
                            bestFallback = reinterpret_cast<void*>(carcass);
                            bestFallbackDistSq = distSq;
                        }
                    }
                }
            }
        }
        node = nextNode;
        ++guard;
    }
    return bestPortal ? bestPortal : bestFallback;
}

uint32_t TryReadCmdVtblSEH(const void* cmd) {
    __try {
        return cmd ? *reinterpret_cast<const uint32_t*>(cmd) : 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

void LogFilteredCmdOnce(const char* tag, uint32_t shipId, uint32_t vtbl, uintptr_t retAddr) {
    static std::mutex s_logMutex;
    static std::unordered_set<uint64_t> s_seen;
    const uint64_t key = (static_cast<uint64_t>(shipId) << 32) ^
                         (static_cast<uint64_t>(vtbl) << 16) ^
                         static_cast<uint64_t>(retAddr);
    {
        std::lock_guard<std::mutex> lock(s_logMutex);
        if (s_seen.size() >= 128u || !s_seen.insert(key).second) {
            return;
        }
    }
    MP_LOG_INFO("[%s] ship=#%u vtbl=0x%08X ret=0x%08X",
                tag, shipId, vtbl, static_cast<uint32_t>(retAddr));
}

bool TryExtractOrderSEH(void* cmdQueuePlus4C0, const void* cmd, bool arenaOnly,
                        OrderType& outType, uint32_t& outShipId, uint32_t& outTargetId,
                        float outDestPos[3], uint32_t& outMoveFlags) {
    __try {
        if (!cmdQueuePlus4C0 || !cmd) return false;
        const auto* ship = reinterpret_cast<const uint8_t*>(cmdQueuePlus4C0) - 0x4C0;
        if (!TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(ship), arenaOnly, outShipId)) {
            return false;
        }

        const uint32_t vtbl = *reinterpret_cast<const uint32_t*>(cmd);
        const auto* cmdBytes = reinterpret_cast<const uint8_t*>(cmd);
        if (vtbl == kVtblCmdMove) {
            outType = OrderType::Move;
            outTargetId = 0u;
            std::memcpy(outDestPos, cmdBytes + 0x08, sizeof(float) * 3);
            outMoveFlags = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x14);
            return true;
        }
        if (vtbl == kVtblCmdAttack || vtbl == kVtblCmdEscort || vtbl == kVtblCmdAttackMissle) {
            const auto* target = *reinterpret_cast<const uint8_t* const*>(cmdBytes + 0x08);
            if (!target) return false;
            outType = (vtbl == kVtblCmdEscort)
                ? OrderType::Escort
                : ((vtbl == kVtblCmdAttackMissle) ? OrderType::AttackMissile : OrderType::Attack);
            outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
            outMoveFlags = 0u;
            return TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(target), arenaOnly, outTargetId);
        }
        if (vtbl == kVtblCmdDock) {
            const auto* target = *reinterpret_cast<const uint8_t* const*>(cmdBytes + 0x08);
            if (!target) return false;
            outType = OrderType::Dock;
            outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
            outMoveFlags = 0u;
            return TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(target), arenaOnly, outTargetId);
        }
        if (vtbl == kVtblCmdComeToPortal) {
            const auto* target = *reinterpret_cast<const uint8_t* const*>(cmdBytes + 0x08);
            if (!target) return false;
            const uint32_t targetVtbl = *reinterpret_cast<const uint32_t*>(target);
            if (targetVtbl == kVtblPortal &&
                TryReadCarcassPosSEH(reinterpret_cast<uintptr_t>(target), outDestPos)) {
                outType = OrderType::ComeToPortal;
                outTargetId = 0u;
                outMoveFlags = 0u;
                return true;
            }
            uint32_t targetId = 0u;
            if (TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(target), arenaOnly, targetId)) {
                outType = OrderType::Dock;
                outTargetId = targetId;
                outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
                outMoveFlags = 1u;
                return true;
            }
            if (TryReadCarcassPosSEH(reinterpret_cast<uintptr_t>(target), outDestPos)) {
                outType = OrderType::ComeToPortal;
                outTargetId = 0u;
                outMoveFlags = 0u;
                return true;
            }
            return false;
        }
        if (vtbl == kVtblCmdStop) {
            outType = OrderType::Stop;
            outTargetId = 0u;
            outDestPos[0] = outDestPos[1] = outDestPos[2] = 0.0f;
            outMoveFlags = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x08);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryExtractRoundPatrolOrderSEH(void* cmdQueuePlus4C0, const void* cmd, bool arenaOnly,
                                   MsgRoundPatrolOrder& outMsg) {
    __try {
        if (!cmdQueuePlus4C0 || !cmd) return false;
        const auto* ship = reinterpret_cast<const uint8_t*>(cmdQueuePlus4C0) - 0x4C0;
        uint32_t shipId = 0u;
        if (!TryReadCarcassNetIdSEH(reinterpret_cast<uintptr_t>(ship), arenaOnly, shipId)) {
            return false;
        }
        const uint32_t vtbl = *reinterpret_cast<const uint32_t*>(cmd);
        if (vtbl != kVtblCmdRoundPatrol) {
            return false;
        }
        const auto* cmdBytes = reinterpret_cast<const uint8_t*>(cmd);
        const float* pts = *reinterpret_cast<const float* const*>(cmdBytes + 0x08);
        const int32_t count = *reinterpret_cast<const int32_t*>(cmdBytes + 0x0C);
        if (!pts || count <= 0) {
            return false;
        }
        const uint8_t n = static_cast<uint8_t>((count > kMaxPatrolWaypoints) ? kMaxPatrolWaypoints : count);
        for (uint32_t i = 0; i < static_cast<uint32_t>(n) * 3u; ++i) {
            if (!std::isfinite(pts[i])) {
                return false;
            }
        }
        std::memset(&outMsg, 0, sizeof(outMsg));
        outMsg.hdr = { MsgType::RoundPatrolOrder, 0, kProtocolVersion };
        outMsg.shipId = shipId;
        outMsg.param2 = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x18);
        outMsg.param3 = *reinterpret_cast<const uint32_t*>(cmdBytes + 0x14);
        outMsg.waypointCount = n;
        std::memcpy(outMsg.waypoints, pts, static_cast<size_t>(n) * sizeof(float) * 3u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsFlightLeaderSEH(void* ship) {
    __try {
        if (!ship || !IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetLeader = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        void* flight = fnGetFlight(ship);
        if (!flight) return true; // standalone ship with no flight
        void* leader = fnGetLeader(flight);
        return (!leader || leader == ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

bool ExecuteRemoteOrderSEH(void* ship, OrderType orderType, void* targetShip, const float destPos[3], uint32_t moveFlags) {
    __try {
        if (!ship || !g_origShipPushCmd) return false;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetLeader = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        void* flight = fnGetFlight(ship);
        void* leader = flight ? fnGetLeader(flight) : nullptr;
        if (leader && leader != ship) {
            // Never push leader-level commands directly onto a wingman (would overwrite TaskWingman with TaskStand).
            ship = leader;
        }
        if (IsShipDockedSEH(ship)) return false;
        alignas(8) uint8_t cmdBuf[64] = {};
        void* cmdQueue = reinterpret_cast<uint8_t*>(ship) + 0x4C0;

        if (orderType == OrderType::Move) {
            auto ctor = reinterpret_cast<FnCmdMoveCtor>(kAddrCmdMoveCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdMoveDtor);
            ctor(cmdBuf, destPos, moveFlags);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Attack && targetShip) {
            auto ctor = reinterpret_cast<FnCmdAttackCtor>(kAddrCmdAttackCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdAttackDtor);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::AttackMissile && targetShip) {
            auto ctor = reinterpret_cast<FnCmdAttackCtor>(kAddrCmdAttackMissleCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdAttackMissleDtor);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Escort && targetShip) {
            auto ctor = reinterpret_cast<FnCmdEscortCtor>(kAddrCmdEscortCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdEscortDtor);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Dock && targetShip) {
            const uintptr_t ctorAddr = (moveFlags == 1u) ? kAddrCmdComeToPortalCtor : kAddrCmdDockCtor;
            const uintptr_t dtorAddr = (moveFlags == 1u) ? kAddrCmdComeToPortalDtor : kAddrCmdDockDtor;
            auto ctor = reinterpret_cast<FnCmdDockCtor>(ctorAddr);
            auto dtor = reinterpret_cast<FnCmdDtor>(dtorAddr);
            ctor(cmdBuf, targetShip);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::ComeToPortal) {
            if (!destPos || !std::isfinite(destPos[0]) || !std::isfinite(destPos[1]) || !std::isfinite(destPos[2])) {
                return false;
            }
            void* portalTarget = FindPortalTargetByPosSEH(destPos, 30.0f);
            if (!portalTarget) {
                return false;
            }
            auto ctor = reinterpret_cast<FnCmdDockCtor>(kAddrCmdComeToPortalCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdComeToPortalDtor);
            ctor(cmdBuf, portalTarget);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        if (orderType == OrderType::Stop) {
            auto ctor = reinterpret_cast<FnCmdStopCtor>(kAddrCmdStopCtor);
            auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdStopDtor);
            ctor(cmdBuf, moveFlags);
            g_origShipPushCmd(cmdQueue, cmdBuf);
            dtor(cmdBuf);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ExecuteRemoteRoundPatrolSEH(void* ship, const MsgRoundPatrolOrder& msg) {
    __try {
        if (!ship || !g_origShipPushCmd) return false;
        if (msg.waypointCount == 0u || msg.waypointCount > kMaxPatrolWaypoints) return false;
        for (uint32_t i = 0; i < static_cast<uint32_t>(msg.waypointCount); ++i) {
            if (!std::isfinite(msg.waypoints[i][0]) ||
                !std::isfinite(msg.waypoints[i][1]) ||
                !std::isfinite(msg.waypoints[i][2])) {
                return false;
            }
        }
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetLeader = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        void* flight = fnGetFlight(ship);
        void* leader = flight ? fnGetLeader(flight) : nullptr;
        if (leader && leader != ship) {
            ship = leader;
        }
        if (IsShipDockedSEH(ship)) return false;
        alignas(8) uint8_t cmdBuf[64] = {};
        void* cmdQueue = reinterpret_cast<uint8_t*>(ship) + 0x4C0;
        EngineVec3ArrayView view{
            &msg.waypoints[0][0],
            static_cast<int32_t>(msg.waypointCount),
            static_cast<int32_t>(msg.waypointCount)
        };
        auto ctor = reinterpret_cast<FnCmdRoundPatrolCtor>(kAddrCmdRoundPatrolCtor);
        auto dtor = reinterpret_cast<FnCmdDtor>(kAddrCmdRoundPatrolDtor);
        ctor(cmdBuf, &view, msg.param2, msg.param3);
        g_origShipPushCmd(cmdQueue, cmdBuf);
        dtor(cmdBuf);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadFlightMemberShipIdSEH(void* member, bool arenaOnly, uint32_t& outShipId) {
    __try {
        if (!member) return false;
        auto fnGetShip = reinterpret_cast<FnFlightMemberGetShip>(kAddrFlightMemberGetShip);
        void* ship = fnGetShip(member);
        if (!ship) return false;
        return TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), arenaOnly, outShipId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyRemoteWingRoleSEH(void* ship, int32_t role) {
    __try {
        if (!ship || !g_origFlightMemberSetRole || role < 0 || role > 3) return false;
        if (!IsShipCarcassSEH(reinterpret_cast<uintptr_t>(ship))) return false;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnFindMember = reinterpret_cast<FnFlightFindMemberByShip>(kAddrFlightFindMemberByShip);
        void* flight = fnGetFlight(ship);
        if (!flight) return false;
        void* member = fnFindMember(flight, ship);
        if (!member) return false;
        g_origFlightMemberSetRole(member, role);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryReadFlightMemberRoleSEH(void* member, int32_t& outRole) {
    __try {
        if (!member) return false;
        outRole = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(member) + 0x04);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall Hook_FlightMemberSetRole(void* ecx, void*, int32_t role) {
    const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
    int32_t prevRole = -1;
    const bool hadPrev = TryReadFlightMemberRoleSEH(ecx, prevRole);
    g_origFlightMemberSetRole(ecx, role);
    if (g_applyingRemoteStance || retAddr != kRetUiSetRole || role < 0 || role > 3 ||
        (hadPrev && prevRole == role)) {
        return;
    }
    const bool isClient = MpSession::IsClientSyncActive();
    const bool isHost = MpSession::IsHostSyncActive();
    if (!isClient && !isHost) {
        return;
    }
    const bool arenaMode = MpSession::IsArenaModeActive();
    uint32_t shipId = 0u;
    if (!TryReadFlightMemberShipIdSEH(ecx, arenaMode, shipId)) {
        return;
    }
    const bool owned = isClient ? (!arenaMode || IsFleet2NetId(shipId)) : (!arenaMode || IsFleet1NetId(shipId));
    if (owned) {
        MpSession::OnLocalShipStanceChanged(StanceKind::WingRole, shipId, 0u, role);
    }
}

int __fastcall Hook_ShipPushCommand(void* ecx, void*, const void* cmd) {
    if (!g_applyingRemoteOrder) {
        const uintptr_t retAddr = reinterpret_cast<uintptr_t>(_ReturnAddress());
        const bool arenaMode = MpSession::IsArenaModeActive();
        const uint32_t cmdVtbl = TryReadCmdVtblSEH(cmd);
        const uintptr_t ecxAddr = reinterpret_cast<uintptr_t>(ecx);
        uint32_t rawShipId = 0u;
        const bool hasRawShipId = (ecxAddr >= 0x4C0u) &&
            TryReadCarcassNetIdNoBodyCheckSEH(ecxAddr - 0x4C0u, arenaMode, rawShipId);

        if (MpSession::IsClientSyncActive()) {
            if (retAddr == kRetPlaceToHangarNotify) {
                return g_origShipPushCmd(ecx, cmd);
            }
            if (retAddr == kRetLaunchExitMove || retAddr == kRetFlightFormationMove) {
                return 1; // suppress internal LaunchController exit Move & local formation Move on Client
            }
            if (arenaMode && hasRawShipId && (IsFleet1NetId(rawShipId) || IsPirateWaveNetId(rawShipId))) {
                return 1; // suppress ALL Client local AI (extracted or not) on Host's Fleet 1 and Pirate waves
            }
            if (!arenaMode || (hasRawShipId && IsFleet2NetId(rawShipId))) {
                if (IsPlayerUiOrderRetAddr(retAddr)) {
                    if (cmdVtbl == kVtblCmdRoundPatrol) {
                        MsgRoundPatrolOrder patrolMsg{};
                        if (TryExtractRoundPatrolOrderSEH(ecx, cmd, arenaMode, patrolMsg)) {
                            MpSession::OnLocalClientRoundPatrol(patrolMsg);
                            return 1;
                        }
                        LogFilteredCmdOnce("ORDER-CLIENT-UNHANDLED", rawShipId, cmdVtbl, retAddr);
                        return 1;
                    }
                    OrderType type{};
                    uint32_t shipId = 0, targetId = 0, moveFlags = 0;
                    float destPos[3] = { 0.0f, 0.0f, 0.0f };
                    if (TryExtractOrderSEH(ecx, cmd, arenaMode, type, shipId, targetId, destPos, moveFlags)) {
                        MpSession::OnLocalClientOrder(type, shipId, targetId, destPos, moveFlags);
                        if (type == OrderType::Stop || type == OrderType::Dock) {
                            return g_origShipPushCmd(ecx, cmd);
                        }
                        return 1;
                    }
                    LogFilteredCmdOnce("ORDER-CLIENT-UNHANDLED", rawShipId, cmdVtbl, retAddr);
                    return 1;
                }
                if (retAddr == kRetFlightTaskSwitch) {
                    return g_origShipPushCmd(ecx, cmd);
                }
                if (IsFlightBroadcastRetAddr(retAddr) && IsClientTacticalBroadcastCmdVtbl(cmdVtbl)) {
                    return g_origShipPushCmd(ecx, cmd);
                }
                if (retAddr == kRetWingmanSplitDock && cmdVtbl == kVtblCmdDock) {
                    return g_origShipPushCmd(ecx, cmd);
                }
                LogFilteredCmdOnce("AI-BLOCK-CLIENT", rawShipId, cmdVtbl, retAddr);
                return 1; // suppress Client local AI / non-UI commands so Client never sends fake orders or drifts
            }
        } else if (MpSession::IsHostSyncActive()) {
            if (arenaMode && hasRawShipId && IsFleet2NetId(rawShipId)) {
                bool allowFleet2Internal =
                    (retAddr == kRetPlaceToHangarNotify) ||
                    (retAddr == kRetFlightTaskSwitch);
                if (!allowFleet2Internal && rawShipId != 2001u) {
                    allowFleet2Internal =
                        IsFleet2AllowedInternalRetAddr(retAddr) ||
                        ((cmdVtbl == kVtblCmdDock || cmdVtbl == kVtblCmdDockWingman || cmdVtbl == kVtblCmdComeToPortal) &&
                         !IsPlayerUiOrderRetAddr(retAddr));
                }
                if (!allowFleet2Internal) {
                    LogFilteredCmdOnce("AI-BLOCK-HOST-F2", rawShipId, cmdVtbl, retAddr);
                    return 1; // shield #2001 Mothership and #2002..#2007 fighters from Host aGrp autonomous AI
                }
            }
            MsgRoundPatrolOrder patrolMsg{};
            const bool extractedPatrol = (cmdVtbl == kVtblCmdRoundPatrol) &&
                TryExtractRoundPatrolOrderSEH(ecx, cmd, arenaMode, patrolMsg);
            OrderType type{};
            uint32_t shipId = 0, targetId = 0, moveFlags = 0;
            float destPos[3] = { 0.0f, 0.0f, 0.0f };
            const bool extracted = !extractedPatrol &&
                TryExtractOrderSEH(ecx, cmd, arenaMode, type, shipId, targetId, destPos, moveFlags);
            const int ret = g_origShipPushCmd(ecx, cmd);
            if (extractedPatrol &&
                retAddr != kRetFlightFormationMove &&
                retAddr != kRetLaunchExitMove &&
                (!arenaMode || IsFleet1NetId(patrolMsg.shipId))) {
                MpSession::OnHostRoundPatrolExecuted(patrolMsg);
            } else if (extracted &&
                type != OrderType::Dock &&
                retAddr != kRetFlightFormationMove &&
                retAddr != kRetLaunchExitMove &&
                (!arenaMode || IsFleet1NetId(shipId))) {
                MpSession::OnHostOrderExecuted(type, shipId, targetId, destPos, moveFlags);
            }
            return ret;
        }
    }
    return g_origShipPushCmd(ecx, cmd);
}

bool CollectFlightMembersRawSEH(void* flight, bool arenaMode, uint32_t outIds[kMaxSyncedFlightMembers], size_t& outCount) {
    outCount = 0;
    __try {
        if (!flight) return false;
        auto* fBytes = reinterpret_cast<uint8_t*>(flight);
        auto fnGetLeaderShip = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        auto fnMemberGetShip = reinterpret_cast<FnFlightMemberGetShip>(kAddrFlightMemberGetShip);
        auto fnSeek          = reinterpret_cast<FnListSeek>(kAddrListSeek);

        void* leaderShip = fnGetLeaderShip(flight);
        if (leaderShip && !ReadIsDeadSEH(leaderShip)) {
            uint32_t leaderId = 0;
            if (TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(leaderShip), arenaMode, leaderId) &&
                leaderId != 0u) {
                outIds[outCount++] = leaderId;
            }
        }

        void* membersList = fBytes + 0xFC;
        const int32_t count = std::clamp(*reinterpret_cast<const int32_t*>(fBytes + 0x104), 0, 16);
        for (int32_t i = 0; i < count && outCount < kMaxSyncedFlightMembers; ++i) {
            fnSeek(membersList, i);
            void* node   = *reinterpret_cast<void**>(fBytes + 0xFC + 0x0C);
            void* member = node ? *reinterpret_cast<void**>(node) : nullptr;
            void* ship   = member ? fnMemberGetShip(member) : nullptr;
            if (!ship || ReadIsDeadSEH(ship)) continue;
            uint32_t netId = 0;
            if (!TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), arenaMode, netId) || netId == 0u) {
                continue;
            }
            bool dup = false;
            for (size_t j = 0; j < outCount; ++j) {
                if (outIds[j] == netId) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                outIds[outCount++] = netId;
            }
        }
        return outCount > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outCount = 0;
        return false;
    }
}

bool CollectFlightMembersFromPtrSEH(void* flight, bool arenaMode, std::vector<uint32_t>& outMemberNetIds) {
    outMemberNetIds.clear();
    uint32_t ids[kMaxSyncedFlightMembers] = {};
    size_t count = 0;
    if (!CollectFlightMembersRawSEH(flight, arenaMode, ids, count)) {
        return false;
    }
    outMemberNetIds.assign(ids, ids + count);
    return !outMemberNetIds.empty();
}

bool TryResolvePilotShipNetIdSEH(void* pilot, bool arenaMode, uint32_t& outNetId) {
    outNetId = 0;
    __try {
        if (!pilot) return false;
        auto fnPilotGetShip = reinterpret_cast<FnPilotGetShip>(kAddrPilotGetShip);
        void* ship = fnPilotGetShip(pilot);
        if (!ship) return false;
        return TryReadCarcassNetIdNoBodyCheckSEH(reinterpret_cast<uintptr_t>(ship), arenaMode, outNetId) && outNetId != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outNetId = 0;
        return false;
    }
}

void* GetShipFlightSEH(void* ship) {
    __try {
        if (!ship) return nullptr;
        auto fnGetFlight = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        return fnGetFlight(ship);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void NotifyLocalFlightChangedIfOwned(void* flight, void* pilot) {
    if (g_applyingRemoteFlight || !flight || !pilot || !MpSession::IsArenaModeActive()) {
        return;
    }
    const bool hostSync   = MpSession::IsHostSyncActive();
    const bool clientSync = MpSession::IsClientSyncActive();
    if (!hostSync && !clientSync) {
        return;
    }
    uint32_t shipNetId = 0;
    if (!TryResolvePilotShipNetIdSEH(pilot, true, shipNetId) || IsBaseMothershipNetId(shipNetId)) {
        return;
    }
    const bool isLocalOwned = (hostSync && IsFleet1NetId(shipNetId)) ||
                              (clientSync && IsFleet2NetId(shipNetId));
    if (!isLocalOwned) {
        return;
    }
    std::vector<uint32_t> members;
    if (CollectFlightMembersFromPtrSEH(flight, true, members)) {
        MpSession::OnLocalFlightChanged(members);
    }
}

int __fastcall Hook_FlightAddPilot(void* ecx, void*, void* pilot) {
    const int ret = g_origFlightAddPilot(ecx, pilot);
    if (ret != 0) {
        NotifyLocalFlightChangedIfOwned(ecx, pilot);
    }
    return ret;
}

void __fastcall Hook_FlightSetLeaderPilot(void* ecx, void*, void* pilot) {
    g_origFlightSetLeaderPilot(ecx, pilot);
    if (pilot) {
        NotifyLocalFlightChangedIfOwned(ecx, pilot);
    }
}

bool IsFlightFullyDockedSEH(void* flight) {
    __try {
        if (!flight) return false;
        auto* fBytes = reinterpret_cast<uint8_t*>(flight);
        auto fnMemberGetShip = reinterpret_cast<FnFlightMemberGetShip>(kAddrFlightMemberGetShip);
        auto fnSeek          = reinterpret_cast<FnListSeek>(kAddrListSeek);

        void* membersList = fBytes + 0xFC;
        const int32_t count = std::clamp(*reinterpret_cast<const int32_t*>(fBytes + 0x104), 0, 16);
        int aliveCount = 0;
        int undockedAliveCount = 0;
        for (int32_t i = 0; i < count; ++i) {
            fnSeek(membersList, i);
            void* node   = *reinterpret_cast<void**>(fBytes + 0xFC + 0x0C);
            void* member = node ? *reinterpret_cast<void**>(node) : nullptr;
            void* ship   = member ? fnMemberGetShip(member) : nullptr;
            if (!ship || ReadIsDeadSEH(ship)) continue;
            ++aliveCount;
            if (!IsShipDockedSEH(ship)) {
                ++undockedAliveCount;
            }
        }
        return (aliveCount > 0 && undockedAliveCount == 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int __fastcall Hook_FlightIsVisible(void* ecx, void*) {
    const int vis = g_origFlightIsVisible(ecx);
    if (vis == 0) {
        return 0;
    }
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive()) &&
        IsFlightFullyDockedSEH(ecx)) {
        return 0;
    }
    return vis;
}

int CheckAndRefreshContactBadgeSEH(void* badge) {
    __try {
        if (!badge) return 1;
        auto* bBytes = reinterpret_cast<const uint8_t*>(badge);
        void* flight = *reinterpret_cast<void* const*>(bBytes + 0x24);
        if (!flight) return 1;
        if (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(flight) + 0x20) != 0u) {
            return 1;
        }
        if (IsFlightFullyDockedSEH(flight)) {
            return 0;
        }
        const int32_t cachedCount = *reinterpret_cast<const int32_t*>(bBytes + 0x14);
        const int32_t flightCount = reinterpret_cast<FnFlightGetCount>(kAddrFlightGetCount)(flight);
        if (flightCount > 0 && cachedCount != flightCount) {
            reinterpret_cast<FnContactBadgeRebuildShips>(kAddrContactBadgeRebuildShips)(badge);
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

void MarkContactsPanelDirtySEH(void* panel) {
    __try {
        if (panel) {
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(panel) + 0x2C) |= 1u;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int __fastcall Hook_ContactBadgeUpdate(void* ecx, void*, float dt) {
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive()) &&
        CheckAndRefreshContactBadgeSEH(ecx) == 0) {
        return 0;
    }
    return g_origContactBadgeUpdate(ecx, dt);
}

void* __fastcall Hook_ContactsPanelAddBadge(void* ecx, void*, void* flight) {
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive()) &&
        flight && IsFlightFullyDockedSEH(flight)) {
        return nullptr;
    }
    return g_origContactsPanelAddBadge(ecx, flight);
}

void __fastcall Hook_ContactsPanelTick(void* ecx, void*, float dt) {
    if (MpSession::IsArenaModeActive() &&
        (MpSession::IsHostSyncActive() || MpSession::IsClientSyncActive())) {
        const ULONGLONG now = GetTickCount64();
        if (now - g_lastContactsPanelSyncMs >= 500u) {
            g_lastContactsPanelSyncMs = now;
            MarkContactsPanelDirtySEH(ecx);
        }
    }
    g_origContactsPanelTick(ecx, dt);
}

bool ApplyRemoteFlightGroupSEH(const uint32_t* memberNetIds, size_t memberCount) {
    __try {
        if (!memberNetIds || memberCount == 0 || !g_origFlightAddPilot || !g_origFlightSetLeaderPilot) {
            return false;
        }
        auto fnGetFlight      = reinterpret_cast<FnShipGetFlight>(kAddrShipGetFlight);
        auto fnGetGroup       = reinterpret_cast<FnFlightGetGroup>(kAddrFlightGetGroup);
        auto fnGetLeaderPilot = reinterpret_cast<FnFlightGetLeaderPilot>(kAddrFlightGetLeaderPilot);
        auto fnGetLeaderShip  = reinterpret_cast<FnFlightGetLeaderShip>(kAddrFlightGetLeaderShip);
        auto fnRemovePilot    = reinterpret_cast<FnFlightRemovePilot>(kAddrFlightRemovePilot);
        auto fnAutoPickLeader = reinterpret_cast<FnFlightAutoPickLeader>(kAddrFlightAutoPickLeader);
        auto fnCreateFlight   = reinterpret_cast<FnGroupCreateFlight>(kAddrGroupCreateFlight);
        auto fnShipGetPilot   = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot);

        void*    ships[kMaxSyncedFlightMembers]  = {};
        void*    pilots[kMaxSyncedFlightMembers] = {};
        uint32_t ids[kMaxSyncedFlightMembers]    = {};
        size_t   n = 0;

        const size_t limit = (memberCount < kMaxSyncedFlightMembers) ? memberCount : kMaxSyncedFlightMembers;
        for (size_t i = 0; i < limit; ++i) {
            const uint32_t netId = memberNetIds[i];
            if (netId == 0u || IsBaseMothershipNetId(netId)) continue;
            void* ship = FindCarcassByNetIdNoBodyCheckSEH(netId);
            if (!ship || ReadIsDeadSEH(ship)) continue;
            void* pilot = fnShipGetPilot(ship);
            if (!pilot) continue;
            ships[n]  = ship;
            pilots[n] = pilot;
            ids[n]    = netId;
            ++n;
        }
        if (n == 0) return false;

        void* leaderOldFlight = fnGetFlight(ships[0]);
        uint32_t curIds[kMaxSyncedFlightMembers] = {};
        size_t curCount = 0;
        if (leaderOldFlight) {
            CollectFlightMembersRawSEH(leaderOldFlight, true, curIds, curCount);
        }

        if (curCount == n && std::memcmp(curIds, ids, n * sizeof(uint32_t)) == 0) {
            return true;
        }

        bool canReuse = (leaderOldFlight != nullptr && curCount > 0);
        if (canReuse) {
            for (size_t ci = 0; ci < curCount; ++ci) {
                bool found = false;
                for (size_t ni = 0; ni < n; ++ni) {
                    if (curIds[ci] == ids[ni]) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    canReuse = false;
                    break;
                }
            }
        }

        void* targetFlight = nullptr;
        if (canReuse) {
            targetFlight = leaderOldFlight;
        } else {
            void* group = leaderOldFlight ? fnGetGroup(leaderOldFlight) : nullptr;
            if (!group) {
                for (size_t i = 1; i < n && !group; ++i) {
                    void* f = fnGetFlight(ships[i]);
                    if (f) group = fnGetGroup(f);
                }
            }
            if (!group) {
                const uint32_t baseStart = IsFleet1NetId(ids[0]) ? 1001u : 2001u;
                for (uint32_t probeId = baseStart; probeId <= baseStart + 6u && !group; ++probeId) {
                    void* s = FindCarcassByNetIdNoBodyCheckSEH(probeId);
                    if (!s || ReadIsDeadSEH(s)) continue;
                    void* f = fnGetFlight(s);
                    if (f) group = fnGetGroup(f);
                }
            }
            if (!group) return false;

            char fltName[48] = {};
            std::snprintf(fltName, sizeof(fltName), "MP_SYNC_FLT_%u", ++g_remoteFlightSeq);
            targetFlight = fnCreateFlight(group, fltName);
            if (!targetFlight) return false;
        }

        for (size_t i = 0; i < n; ++i) {
            void* curFlight = fnGetFlight(ships[i]);
            if (curFlight == targetFlight) {
                continue;
            }
            if (curFlight && curFlight != targetFlight) {
                fnRemovePilot(curFlight, pilots[i]);
                if (!fnGetLeaderPilot(curFlight)) {
                    fnAutoPickLeader(curFlight);
                }
            }
            g_origFlightAddPilot(targetFlight, pilots[i]);
            void** shipVtbl = *reinterpret_cast<void***>(ships[i]);
            if (shipVtbl && shipVtbl[0x50 / sizeof(void*)]) {
                auto fnOnFltChanged = reinterpret_cast<FnShipOnFlightChanged>(shipVtbl[0x50 / sizeof(void*)]);
                fnOnFltChanged(ships[i]);
            }
        }

        if (fnGetLeaderShip(targetFlight) != ships[0]) {
            g_origFlightSetLeaderPilot(targetFlight, pilots[0]);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

bool MpHooks::ExecuteRemoteOrder(void* ship, OrderType orderType, void* targetShip, const float destPos[3], uint32_t moveFlags) {
    g_applyingRemoteOrder = true;
    const bool ok = ExecuteRemoteOrderSEH(ship, orderType, targetShip, destPos, moveFlags);
    g_applyingRemoteOrder = false;
    return ok;
}

bool MpHooks::ExecuteRemoteRoundPatrol(void* ship, const MsgRoundPatrolOrder& msg) {
    g_applyingRemoteOrder = true;
    const bool ok = ExecuteRemoteRoundPatrolSEH(ship, msg);
    g_applyingRemoteOrder = false;
    return ok;
}

bool MpHooks::ApplyRemoteWingRole(void* ship, int32_t role) {
    g_applyingRemoteStance = true;
    const bool ok = ApplyRemoteWingRoleSEH(ship, role);
    g_applyingRemoteStance = false;
    return ok;
}

bool MpHooks::IsFlightLeader(void* ship) {
    return IsFlightLeaderSEH(ship);
}

bool MpHooks::CollectFlightMembers(uint32_t anyMemberNetId, std::vector<uint32_t>& outMemberNetIds) {
    outMemberNetIds.clear();
    void* ship = FindCarcassByNetIdNoBodyCheckSEH(anyMemberNetId);
    if (!ship || ReadIsDeadSEH(ship)) return false;
    void* flight = GetShipFlightSEH(ship);
    return CollectFlightMembersFromPtrSEH(flight, true, outMemberNetIds);
}

bool MpHooks::ApplyRemoteFlightGroup(const std::vector<uint32_t>& memberNetIds) {
    if (memberNetIds.empty()) return false;
    g_applyingRemoteFlight = true;
    const bool ok = ApplyRemoteFlightGroupSEH(memberNetIds.data(), memberNetIds.size());
    g_applyingRemoteFlight = false;
    if (ok) {
        MP_LOG_INFO("[FLIGHT] Synced remote flight (%zu ships, leader=#%u)",
                    memberNetIds.size(), memberNetIds[0]);
    }
    return ok;
}

} // namespace swmp
