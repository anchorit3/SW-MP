#pragma once

#include <cstdint>
#include <string>

namespace swmp::lobby {

enum class Text {
    Title, PlayerName, HostIp, Port, HintEdit,
    Host, Join, Disconnect, Cancel, Mode, ModeCoop, ModeDuel, Budget, EditFleet, Ready, NotReady, Start, Back,
    StatusIdle, StatusHosting, StatusConnecting, StatusConnected, StatusFailed, YourAddress,
    You, Partner, PartnerWaiting, Pilots, StateReady, StateNotReady, StateOverBudget,
    NextReady, PartnerLeft, NextFixBudget, NextWaitPartner, NextWaitHost, NextStart, VersionMismatch, ChatHint,
    FleetTitle, FleetSpent, FleetOver, Mothership, EmptySlot, UnitCost, EmptyHint,
    AddPilot, RemovePilot, AutoEquip, Strip, StarterFleet, BackToLobby,
    Commander, Pilot, Variant, Hull, Skin, Turret, System, BigGun, SmallGun, Rocket, EmptyModule,
    Count,
};

void DetectLanguage();
bool IsPolish();
const char* Tr(Text id);
std::string Credits(uint32_t amount);
std::string FactionName(const std::string& factionDisplayName);

}
