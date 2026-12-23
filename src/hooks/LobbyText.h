#pragma once

#include <cstdint>
#include <string>

namespace swmp::lobby {

enum class Text {
    Title, LobbyTitle, PlayerName, HostIp, Port, HintEdit, Host, Join, Cancel, ModeCoop, ModeDuel, ModeCampaign, Budget,
    Ready, Start, Back, StatusHosting, StatusConnecting, StatusFailed, YourAddress, Connection, You, Partner,
    PartnerWaiting, Pilots, StateReady, StateNotReady, StateOverBudget, Money, MoneyRows, CampaignRows,
    CampaignContract, CampaignNew, CampaignDebt, CampaignReward,
    CampaignSyncing, CampaignDifferentSave, CampaignClientNewer, CampaignConflict, CampaignSyncError,
    NextFleetMeanwhile,
    NextReady, PartnerLeft, PartnerDisconnected, NextFixBudget, NextWaitPartner, NextWaitHost, NextStart, VersionMismatch, News,
    ChatHint, ChatOffline, MissionCoop, MissionDuel, MissionCampaign, MissionChosen, BudgetStory, Mothership, EmptyHint,
    AddPilot, RemovePilot, PickPilot, PickCommander, Commander, Pilot, Variant, Hull, Turret, System, BigGun,
    SmallGun, Rocket, BigGuns, SmallGuns, Rockets, Systems, HullStats, ShopHint, NoSlot, SquadPaint, MixedPaint, ChatSoon,
    Count,
};

void DetectLanguage();
bool IsPolish();
const char* Tr(Text id);
std::string Credits(uint32_t amount);
std::string PaintName(size_t baseVariant);
std::string PilotRole(const std::string& role);

}
