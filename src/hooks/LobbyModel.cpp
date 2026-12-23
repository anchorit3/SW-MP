#include "LobbyModel.h"

#include "../core/Logger.h"
#include "../core/Version.h"

#include <Windows.h>

namespace swmp::lobby {

namespace {

LobbyProfile g_profile;
bool         g_loaded = false;
uint32_t     g_starterBudget = 0;
bool         g_starterForClient = false;

std::string ProfilePath() {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    const std::string exe = path;
    return exe.substr(0, exe.find_last_of("\\/") + 1) + "sw_mp.ini";
}

bool PlaysAsClient(const SessionSnapshot& session) {
    return session.isActive && !session.isHost;
}

void UseStarterFleet(uint32_t budgetCredits, bool forClient) {
    g_starterBudget = budgetCredits;
    g_starterForClient = forClient;
    MpSession::UpdateLocalFleetConfig(MakeStarterFleet(budgetCredits, forClient));
}

}

void LoadProfileOnce() {
    if (g_loaded) return;
    g_loaded = true;
    const bool found = LoadLobbyProfile(ProfilePath(), g_profile);
    MP_LOG_INFO("[LOBBY] Profile %s (custom fleet=%d)", found ? "loaded" : "not found, using defaults",
                g_profile.hasCustomFleet ? 1 : 0);
    MpSession::RequestSetBudget(g_profile.budgetCredits, g_profile.mode);
    if (g_profile.hasCustomFleet) MpSession::UpdateLocalFleetConfig(g_profile.holdings.fleet);
}

void SaveProfile() {
    if (!SaveLobbyProfile(ProfilePath(), g_profile)) MP_LOG_ERROR("[LOBBY] Could not write sw_mp.ini");
}

const LobbyProfile& Profile() {
    return g_profile;
}

void SetConnectionFields(const std::string& name, const std::string& ip, uint16_t port) {
    g_profile.playerName = name;
    g_profile.targetIp = ip;
    g_profile.port = port;
}

void SetMatchRules(uint32_t budgetCredits, ArenaPreset mode) {
    g_profile.budgetCredits = budgetCredits;
    g_profile.mode = mode;
    MpSession::RequestSetBudget(budgetCredits, mode);
    SaveProfile();
}

fleet::Holdings CurrentHoldings() {
    return {MpSession::GetLocalFleetConfig(), g_profile.holdings.stock, g_profile.holdings.saleLosses};
}

uint32_t SpentCredits() {
    return fleet::TotalCost(CurrentHoldings());
}

void ApplyHoldings(const fleet::Holdings& holdings) {
    g_profile.hasCustomFleet = true;
    g_profile.holdings = holdings;
    MpSession::UpdateLocalFleetConfig(holdings.fleet);
    SaveProfile();
}

void ResetToStarterFleet() {
    g_profile.hasCustomFleet = false;
    g_profile.holdings = {};
    const SessionSnapshot session = MpSession::GetSnapshot();
    UseStarterFleet(session.budgetCredits, PlaysAsClient(session));
    SaveProfile();
}

void KeepStarterFleetInSync(const SessionSnapshot& session) {
    if (g_profile.hasCustomFleet) return;
    const bool forClient = PlaysAsClient(session);
    if (session.budgetCredits == g_starterBudget && forClient == g_starterForClient) return;
    UseStarterFleet(session.budgetCredits, forClient);
}

bool CanChangeRules(const SessionSnapshot& session) {
    return !PlaysAsClient(session);
}

bool IsOverBudget(const SessionSnapshot& session) {
    if (IsCampaignPreset(session.customMode)) return false;
    return SpentCredits() > session.budgetCredits;
}

bool HasVersionMismatch(const SessionSnapshot& session) {
    return session.protocolMismatch ||
           (session.isConnected && !session.remoteVersion.empty() && session.remoteVersion != kSwMpVersion);
}

}
