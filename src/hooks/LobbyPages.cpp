#include "LobbyPages.h"

#include "CampaignHooks.h"
#include "LobbyModel.h"
#include "LobbyText.h"
#include "LobbyTiles.h"

#include "../game/ContractCatalog.h"
#include "../net/ChatFormat.h"
#include "../net/LocalAddress.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>

namespace swmp::lobby {

namespace {

constexpr uint32_t kMouseMessage      = 0x6005;
constexpr uint32_t kFocusedFieldColor = 0xFFC0E0E0;
constexpr uint32_t kIdleFieldColor    = 0xFF408080;
constexpr int      kNoField           = -1;
constexpr size_t   kPages             = static_cast<size_t>(Page::Count);
constexpr size_t   kChatLines         = 19;
constexpr size_t   kMissions          = 3;
constexpr size_t   kRecentChatLines   = 3;
constexpr size_t   kLongestRecentLine = 38;

enum EditField { kNameField, kIpField, kPortField, kChatField, kLobbyChatField, kFieldCount };

constexpr ArenaPreset kMissionModes[kMissions] = {
    ArenaPreset::CoopCustomHangar,
    ArenaPreset::DuelCustomHangar,
    ArenaPreset::CoopCampaign,
};

struct MissionCard {
    gui::Visibility selection;
    gui::TextSlot   mark;
};

struct LobbyView {
    std::array<void*, kFieldCount> edits{};
    std::array<void*, kFieldCount> panels{};
    std::array<gui::Visibility, kPages> pages;
    std::array<gui::Visibility, kPages> backgrounds;
    gui::Visibility lobbyBackground;
    std::array<PageTab, kPages> tabs;
    std::array<PilotTile, kMaxPilotSlots> you;
    std::array<PilotTile, kMaxPilotSlots> partner;
    gui::TextSlot   youTitle;
    gui::TextSlot   youState;
    gui::TextSlot   partnerTitle;
    gui::TextSlot   partnerState;
    gui::TextSlot   moneyNames;
    gui::TextSlot   moneyValues;
    gui::TextSlot   waiting;
    gui::TextSlot   nextStep;
    gui::Visibility connectPanel;
    gui::Visibility waitingPanel;
    gui::Visibility partnerPanel;
    gui::Button     cancel;
    gui::Button     disconnect;
    gui::Button     previous;
    gui::Button     next;
    std::array<gui::TextSlot, kChatLines> chat;
    std::array<gui::TextSlot, kRecentChatLines> recentChat;
    std::array<MissionCard, kMissions>    missions;
    gui::TextSlot   budgetTitle;
    gui::TextSlot   budgetText;
    gui::TextSlot   budget;
    gui::Button     budgetDown;
    gui::Button     budgetUp;
    int             focus = kNoField;
    int             firstField = kNoField;
    int             fieldCount = 0;
};

LobbyView   g_view;
Page        g_page = Page::Lobby;
bool        g_wasActive = false;
bool        g_connectionLost = false;
bool        g_disconnectRequested = false;
std::string g_lastSeenChat;

void FocusField(int field) {
    for (int i = 0; i < kFieldCount; ++i) {
        gui::SetKeyboardFocus(g_view.edits[i], i == field);
        gui::SetPanelColor(g_view.panels[i], i == field ? kFocusedFieldColor : kIdleFieldColor);
    }
    g_view.focus = field;
}

void SetActiveFields(int first, int count) {
    if (g_view.firstField == first && g_view.fieldCount == count) return;
    g_view.firstField = first;
    g_view.fieldCount = count;
    FocusField(first);
}

bool IsActiveField(int field) {
    return field >= g_view.firstField && field < g_view.firstField + g_view.fieldCount;
}

void ShowFields(const SessionSnapshot& session) {
    if (g_page == Page::News && session.isConnected) {
        SetActiveFields(kChatField, 1);
    } else if (g_page == Page::Lobby && session.isConnected) {
        SetActiveFields(kLobbyChatField, 1);
    } else if (g_page == Page::Lobby && !session.isActive) {
        SetActiveFields(kNameField, kChatField);
    } else {
        SetActiveFields(kNoField, 0);
    }
}

void StoreFields() {
    const std::string name = gui::GetText(g_view.edits[kNameField]);
    const std::string ip = gui::GetText(g_view.edits[kIpField]);
    const int port = std::atoi(gui::GetText(g_view.edits[kPortField]).c_str());
    SetConnectionFields(name.empty() ? "Player" : name, ip.empty() ? "127.0.0.1" : ip,
                        static_cast<uint16_t>(std::clamp(port, 1024, 65535)));
    SaveProfile();
}

bool IsCompatible(const SessionSnapshot& session) {
    return session.isConnected && !HasVersionMismatch(session);
}

bool CanStart(const SessionSnapshot& session) {
    if (!IsCompatible(session) || !session.isHost || !session.localReady || !session.remoteReady) {
        return false;
    }
    if (IsCampaignPreset(session.customMode) && session.campaignSyncStatus != CampaignSyncStatus::Synced) {
        return false;
    }
    return true;
}

void __cdecl OnHost(void*) {
    StoreFields();
    g_connectionLost = false;
    MpSession::RequestHost(Profile().playerName, Profile().port);
}

void __cdecl OnJoin(void*) {
    StoreFields();
    g_connectionLost = false;
    MpSession::RequestConnect(Profile().playerName, Profile().targetIp, Profile().port);
}

void __cdecl OnDisconnect(void*) {
    g_disconnectRequested = true;
    g_connectionLost = false;
    MpSession::RequestDisconnect();
}

template <size_t Index>
void __cdecl OnMission(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (CanChangeRules(session)) SetMatchRules(session.budgetCredits, kMissionModes[Index]);
}

template <int Step>
void __cdecl OnBudget(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (!CanChangeRules(session)) return;
    if (IsCampaignPreset(session.customMode)) {
        const CampaignHooks::LobbyCampaignSummary sum = CampaignHooks::GetLobbyCampaignSummary();
        const bool hasDebt = (sum.p1Debt > 0 || sum.p2Debt > 0);
        const auto avail = GetAvailableContracts(hasDebt, sum.completedContracts);
        if (avail.size() < 2) return;
        const std::string curId = ResolveSelectedContractId(hasDebt, sum.completedContracts, session.selectedContractId);
        size_t curIdx = 0;
        for (size_t i = 0; i < avail.size(); ++i) {
            if (avail[i]->contractId == curId) {
                curIdx = i;
                break;
            }
        }
        const size_t nextIdx = (curIdx + avail.size() + (Step > 0 ? 1 : avail.size() - 1)) % avail.size();
        MpSession::RequestSetCampaignContract(avail[nextIdx]->contractId);
        return;
    }
    const auto* end = kBudgetPresets + kBudgetPresetCount;
    const auto* next = Step > 0 ? std::upper_bound(kBudgetPresets, end, session.budgetCredits)
                                : std::lower_bound(kBudgetPresets, end, session.budgetCredits) - 1;
    if (next >= kBudgetPresets && next < end) SetMatchRules(*next, session.customMode);
}

template <size_t Index>
void __cdecl OnTab(void*) {
    OpenPage(static_cast<Page>(Index));
}

void __cdecl OnPrevious(void*) {
    if (g_page == Page::Lobby) {
        gui::CloseTopScreen();
    } else {
        OpenPage(static_cast<Page>(static_cast<int>(g_page) - 1));
    }
}

void __cdecl OnNext(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (!session.isConnected) {
        OpenPage(static_cast<Page>((static_cast<int>(g_page) + 1) % static_cast<int>(Page::Count)));
    } else if (CanStart(session)) {
        if (IsCampaignPreset(session.customMode)) {
            const CampaignHooks::LobbyCampaignSummary sum = CampaignHooks::GetLobbyCampaignSummary();
            const bool hasDebt = (sum.p1Debt > 0 || sum.p2Debt > 0);
            const std::string contractId = ResolveSelectedContractId(hasDebt, sum.completedContracts, session.selectedContractId);
            MpSession::RequestLaunchCampaignContract(contractId);
        } else {
            MpSession::RequestLaunchCustomMatch(session.customMode);
        }
    } else if (IsCompatible(session)) {
        MpSession::RequestSetReady(!session.localReady);
    }
}

std::string LocalAddress() {
    std::string text;
    for (const std::string& address : ShareableAddresses()) text += (text.empty() ? "" : ", ") + address;
    return text;
}

std::string Labelled(Text label, const std::string& value) {
    return std::string(Tr(label)) + ": " + value;
}

void ShowReadiness(gui::TextSlot& state, bool ready, bool overBudget) {
    if (overBudget) {
        state.Set(Tr(Text::StateOverBudget), kColorRed);
    } else {
        state.Set(Tr(ready ? Text::StateReady : Text::StateNotReady), ready ? kColorGreen : kColorOrange);
    }
}

void ShowTeams(const SessionSnapshot& session, const PlayerFleetConfig& own) {
    const std::string ownName = session.isActive ? session.playerName : gui::GetText(g_view.edits[kNameField]);
    g_view.youTitle.Set(PlainText(Labelled(Text::You, ownName)));
    for (size_t i = 0; i < kMaxPilotSlots; ++i) g_view.you[i].ShowUnit(own, i + 1, false);
    if (session.isConnected || IsOverBudget(session)) {
        ShowReadiness(g_view.youState, session.localReady, IsOverBudget(session));
    } else {
        g_view.youState.Set("");
    }

    const bool present = session.isConnected && session.hasRemoteFleet;
    if (!session.isConnected) {
        g_view.partnerTitle.Set(Tr(Text::Connection));
        g_view.partnerState.Set("");
        return;
    }
    g_view.partnerTitle.Set(PlainText(Labelled(Text::Partner, present ? session.remotePlayerName : Tr(Text::PartnerWaiting))));
    if (!present) {
        g_view.partnerState.Set("");
        for (PilotTile& tile : g_view.partner) tile.ShowEmpty(false);
        return;
    }
    ShowReadiness(g_view.partnerState, session.remoteReady,
                  !IsCampaignPreset(session.customMode) && session.remoteSpent > session.budgetCredits);
    const PlayerFleetConfig remote = MpSession::GetRemoteFleetConfig();
    for (size_t i = 0; i < kMaxPilotSlots; ++i) g_view.partner[i].ShowUnit(remote, i + 1, false);
}

void ShowMoney(const SessionSnapshot& session) {
    if (IsCampaignPreset(session.customMode)) {
        const CampaignHooks::LobbyCampaignSummary sum = CampaignHooks::GetLobbyCampaignSummary();
        g_view.moneyNames.Set(Tr(Text::CampaignRows));
        const std::string saveText = sum.loaded ? ("rev " + std::to_string(sum.revision)) : std::string(Tr(Text::CampaignNew));
        g_view.moneyValues.Set(std::string(Tr(Text::ModeCampaign)) + "|" + saveText + "|" +
                               Credits(static_cast<uint32_t>(std::max(0, sum.p1Credits))) + "|" +
                               Credits(static_cast<uint32_t>(std::max(0, sum.p2Credits))));
        return;
    }
    g_view.moneyNames.Set(Tr(Text::MoneyRows));
    const uint32_t spent = SpentCredits();
    const int64_t left = static_cast<int64_t>(session.budgetCredits) - spent;
    g_view.moneyValues.Set(std::string(Tr(session.customMode == ArenaPreset::DuelCustomHangar ? Text::ModeDuel : Text::ModeCoop)) + "|" +
                           Credits(session.budgetCredits) + "|" + Credits(spent) + "|" +
                           (left < 0 ? "-" + Credits(static_cast<uint32_t>(-left)) : Credits(static_cast<uint32_t>(left))));
}

std::string WaitingText(const SessionSnapshot& session) {
    static std::string address;
    if (!session.isActive || !session.isHost) {
        address.clear();
        return Tr(Text::StatusConnecting);
    }
    if (address.empty()) address = LocalAddress();
    return std::string(Tr(Text::StatusHosting)) + "||" + Labelled(Text::YourAddress, address.empty() ? "?" : address) + "|port " +
           std::to_string(session.port) + "||" + Tr(Text::ChatSoon);
}

std::string NextStep(const SessionSnapshot& session) {
    if (HasVersionMismatch(session)) return Tr(Text::VersionMismatch);
    if (IsOverBudget(session)) return Tr(Text::NextFixBudget);
    if (!session.isConnected) {
        switch (ResolveLobbyBannerKind(false, session.isActive, session.partnerDisconnected,
                                       g_connectionLost, session.partnerLeftMatch)) {
        case LobbyBannerKind::PartnerDisconnected: return Tr(Text::PartnerDisconnected);
        case LobbyBannerKind::StatusFailed:        return Tr(Text::StatusFailed);
        case LobbyBannerKind::PartnerLeft:         return Tr(Text::PartnerLeft);
        case LobbyBannerKind::NextFleetMeanwhile:  return Tr(Text::NextFleetMeanwhile);
        default:                                   return Tr(Text::HintEdit);
        }
    }
    if (IsCampaignPreset(session.customMode) && session.campaignSyncStatus != CampaignSyncStatus::Synced) {
        switch (session.campaignSyncStatus) {
        case CampaignSyncStatus::DifferentCampaign: return Tr(Text::CampaignDifferentSave);
        case CampaignSyncStatus::ClientNewer:       return Tr(Text::CampaignClientNewer);
        case CampaignSyncStatus::Conflict:          return Tr(Text::CampaignConflict);
        case CampaignSyncStatus::Error:             return Tr(Text::CampaignSyncError);
        default:                                    return Tr(Text::CampaignSyncing);
        }
    }
    if (!session.localReady) return Tr(session.partnerLeftMatch ? Text::PartnerLeft : Text::NextReady);
    if (!session.remoteReady) return Tr(Text::NextWaitPartner);
    return Tr(session.isHost ? Text::NextStart : Text::NextWaitHost);
}

void ShowNavigation(const SessionSnapshot& session) {
    for (size_t i = 0; i < kPages; ++i) {
        const bool active = static_cast<size_t>(g_page) == i;
        g_view.pages[i].Set(active);
        g_view.backgrounds[i].Set(active);
        g_view.tabs[i].SetActive(active);
    }
    g_view.lobbyBackground.Set(g_page == Page::Lobby);
    const bool unread = session.isConnected && !session.chat.empty() && session.chat.back() != g_lastSeenChat;
    g_view.tabs[static_cast<size_t>(Page::News)].SetCaption(std::string(Tr(Text::News)) + (unread ? " (!)" : ""));

    g_view.disconnect.SetVisible(session.isActive);
    g_view.previous.SetCaption(LocalizedOr("#UI_Prev", Tr(Text::Back)));
    if (!session.isConnected) {
        g_view.next.SetCaption(LocalizedOr("#UI_Next", ">"));
        g_view.next.SetEnabled(true);
        return;
    }
    g_view.next.SetCaption(Tr(CanStart(session) ? Text::Start : session.localReady ? Text::Cancel : Text::Ready));
    const bool campaignBlocked = IsCampaignPreset(session.customMode) &&
                                 session.campaignSyncStatus != CampaignSyncStatus::Synced &&
                                 !session.localReady;
    g_view.next.SetEnabled(IsCompatible(session) && !campaignBlocked && (session.localReady || !IsOverBudget(session)));
}

void ShowRecentChat(const SessionSnapshot& session) {
    const size_t shown = (std::min)(kRecentChatLines, session.chat.size());
    const size_t first = session.chat.size() - shown;
    for (size_t i = 0; i < kRecentChatLines; ++i) {
        g_view.recentChat[i].Set(i < shown ? Excerpt(PlainText(session.chat[first + i]), kLongestRecentLine)
                                 : i == 0 ? Tr(Text::ChatHint) : "");
    }
    if (!session.chat.empty()) g_lastSeenChat = session.chat.back();
}

void ShowLobbyPage(const SessionSnapshot& session, const PlayerFleetConfig& own) {
    g_view.connectPanel.Set(!session.isActive);
    g_view.waitingPanel.Set(session.isActive && !session.isConnected);
    g_view.partnerPanel.Set(session.isConnected);
    ShowTeams(session, own);
    ShowMoney(session);
    if (session.isConnected) ShowRecentChat(session);
    g_view.waiting.Set(WaitingText(session));
    g_view.nextStep.Set(NextStep(session));
}

void ShowNewsPage(const SessionSnapshot& session) {
    gui::SetVisible(g_view.panels[kChatField], session.isConnected);
    for (size_t i = 0; i < kChatLines; ++i) {
        const bool hint = i == 0 && session.chat.empty();
        g_view.chat[i].Set(i < session.chat.size() ? PlainText(session.chat[i])
                           : hint ? Tr(session.isConnected ? Text::ChatHint : Text::ChatOffline) : "");
    }
    if (!session.chat.empty()) g_lastSeenChat = session.chat.back();

    const bool canChange = CanChangeRules(session);
    for (size_t i = 0; i < kMissions; ++i) {
        const bool chosen = session.customMode == kMissionModes[i];
        g_view.missions[i].selection.Set(chosen);
        g_view.missions[i].mark.Set(chosen ? Tr(Text::MissionChosen) : "");
    }
    if (IsCampaignPreset(session.customMode)) {
        const CampaignHooks::LobbyCampaignSummary sum = CampaignHooks::GetLobbyCampaignSummary();
        const bool hasDebt = (sum.p1Debt > 0 || sum.p2Debt > 0);
        const auto avail = GetAvailableContracts(hasDebt, sum.completedContracts);
        const std::string selectedId = ResolveSelectedContractId(hasDebt, sum.completedContracts, session.selectedContractId);
        const ContractDefinition* contract = FindContractById(selectedId);
        g_view.budgetTitle.Set(Tr(Text::CampaignContract));
        if (contract) {
            const int32_t rewardEach = contract->rewardCreditsTotal / 2;
            const std::string saveLabel = sum.loaded ? ("rev " + std::to_string(sum.revision)) : std::string(Tr(Text::CampaignNew));
            std::string body = Excerpt(PlainText(contract->briefing), 140) + "|" +
                               std::string(Tr(Text::CampaignReward)) + ": +" +
                               Credits(static_cast<uint32_t>(std::max(0, rewardEach))) + " (" + saveLabel + ")";
            if (hasDebt) {
                body += "|" + std::string(Tr(Text::CampaignDebt));
            }
            g_view.budgetText.Set(body);
            g_view.budget.Set(Excerpt(PlainText(contract->title), 30));
        } else {
            g_view.budgetText.Set("");
            g_view.budget.Set("-");
        }
        const bool canCycle = canChange && avail.size() > 1;
        g_view.budgetDown.SetVisible(canCycle);
        g_view.budgetUp.SetVisible(canCycle);
        g_view.budgetDown.SetEnabled(canCycle);
        g_view.budgetUp.SetEnabled(canCycle);
        return;
    }
    g_view.budgetTitle.Set(Tr(Text::Budget));
    g_view.budgetText.Set(Tr(Text::BudgetStory));
    g_view.budget.Set(Credits(session.budgetCredits));
    g_view.budgetDown.SetVisible(canChange);
    g_view.budgetUp.SetVisible(canChange);
    g_view.budgetDown.SetEnabled(session.budgetCredits > kBudgetPresets[0]);
    g_view.budgetUp.SetEnabled(session.budgetCredits < kBudgetPresets[kBudgetPresetCount - 1]);
}

void TrackConnection(const SessionSnapshot& session) {
    if (g_wasActive && !session.isActive) {
        g_connectionLost = !g_disconnectRequested;
        g_disconnectRequested = false;
        g_lastSeenChat.clear();
        MpSession::RequestSetBudget(Profile().budgetCredits, Profile().mode);
    }
    g_wasActive = session.isActive;
}

bool IsGameInForeground() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

template <int Key>
bool WasKeyPressed() {
    static bool wasDown = false;
    const bool down = IsGameInForeground() && (GetAsyncKeyState(Key) & 0x8000) != 0;
    const bool pressed = down && !wasDown;
    wasDown = down;
    return pressed;
}

void SendChat() {
    const int field = g_view.focus;
    const std::string text = gui::GetText(g_view.edits[field]);
    if (text.find_first_not_of(' ') == std::string::npos) return;
    MpSession::RequestSendChat(text);
    gui::SetText(g_view.edits[field], "");
    FocusField(field);
}

void HandleKeys() {
    if (WasKeyPressed<VK_TAB>() && g_view.fieldCount > 1) {
        FocusField(g_view.firstField + (g_view.focus - g_view.firstField + 1) % g_view.fieldCount);
    }
    if (WasKeyPressed<VK_RETURN>() && (g_view.focus == kChatField || g_view.focus == kLobbyChatField)) SendChat();
}

void BindFields(void* window) {
    static constexpr const char* kEditNames[kFieldCount] = {"pEditName", "pEditIp", "pEditPort", "pEditChat",
                                                              "pEditLobbyChat"};
    static constexpr const char* kPanelNames[kFieldCount] = {"pPanelName", "pPanelIp", "pPanelPort", "pPanelChat",
                                                               "pPanelLobbyChat"};
    for (int i = 0; i < kFieldCount; ++i) {
        g_view.edits[i] = gui::FindWidget(window, kEditNames[i]);
        g_view.panels[i] = gui::FindWidget(window, kPanelNames[i]);
        gui::SetEnabled(g_view.edits[i], true);
    }
    gui::SetText(g_view.edits[kNameField], Profile().playerName);
    gui::SetText(g_view.edits[kIpField], Profile().targetIp);
    gui::SetText(g_view.edits[kPortField], std::to_string(Profile().port));
}

void BindNavigation(void* window) {
    static constexpr const char* kPageNames[kPages] = {"pPageLobby", "pPageTeam", "pPageBase", "pPageNews"};
    static constexpr gui::ClickHandler kTabHandlers[kPages] = {&OnTab<0>, &OnTab<1>, &OnTab<2>, &OnTab<3>};
    for (size_t i = 0; i < kPages; ++i) {
        const std::string suffix = std::to_string(i);
        g_view.pages[i].Bind(gui::FindWidget(window, kPageNames[i]));
        g_view.backgrounds[i].Bind(gui::FindWidget(window, ("pBg" + suffix).c_str()));
        g_view.tabs[i].Bind(window, "pWinTab" + suffix, kTabHandlers[i]);
    }
    g_view.lobbyBackground.Bind(gui::FindWidget(window, "pBG"));
    g_view.tabs[0].SetCaption(Tr(Text::Title));
    g_view.tabs[1].SetCaption(LocalizedOr("#UI_IMTeam", Tr(Text::Pilots)));
    g_view.tabs[2].SetCaption(LocalizedOr("#UI_IMMothership", Tr(Text::Mothership)));
    g_view.previous.Bind(gui::FindWidget(window, "pWinPrev"), &OnPrevious);
    g_view.next.Bind(gui::FindWidget(window, "pWinNext"), &OnNext);
    g_view.disconnect.Bind(gui::FindWidget(window, "pDisconnect"), &OnDisconnect);
}

void BindLobbyPage(void* window) {
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        const std::string suffix = std::to_string(i);
        g_view.you[i].Bind(gui::FindWidget(window, ("pYouPilot" + suffix).c_str()), nullptr);
        g_view.partner[i].Bind(gui::FindWidget(window, ("pPartnerPilot" + suffix).c_str()), nullptr);
    }
    g_view.youTitle.Bind(gui::FindWidget(window, "pYouHeaderText"));
    g_view.youState.Bind(gui::FindWidget(window, "pYouState"));
    g_view.partnerTitle.Bind(gui::FindWidget(window, "pPartnerHeaderText"));
    g_view.partnerState.Bind(gui::FindWidget(window, "pPartnerState"));
    g_view.moneyNames.Bind(gui::FindWidget(window, "pMoneyNames"));
    g_view.moneyValues.Bind(gui::FindWidget(window, "pMoneyValues"));
    g_view.moneyNames.Set(Tr(Text::MoneyRows));
    g_view.waiting.Bind(gui::FindWidget(window, "pWaitingText"));
    g_view.nextStep.Bind(gui::FindWidget(window, "pNextStep"));
    g_view.connectPanel.Bind(gui::FindWidget(window, "pConnect"));
    g_view.waitingPanel.Bind(gui::FindWidget(window, "pWaiting"));
    g_view.partnerPanel.Bind(gui::FindWidget(window, "pPartnerTeam"));
    g_view.cancel.Bind(gui::FindWidget(window, "pCancel"), &OnDisconnect);
    g_view.cancel.SetCaption(Tr(Text::Cancel));

    gui::Button host;
    host.Bind(gui::FindWidget(window, "pHost"), &OnHost);
    host.SetCaption(Tr(Text::Host));
    gui::Button join;
    join.Bind(gui::FindWidget(window, "pJoin"), &OnJoin);
    join.SetCaption(Tr(Text::Join));

    for (size_t i = 0; i < kRecentChatLines; ++i) {
        g_view.recentChat[i].Bind(gui::FindWidget(window, ("pRecentChat" + std::to_string(i)).c_str()));
    }
    gui::SetText(gui::FindWidget(window, "pRecentChatHeaderText"), Tr(Text::News));
    gui::SetText(gui::FindWidget(window, "pLobbyTitle"), Tr(Text::LobbyTitle));
    gui::SetText(gui::FindWidget(window, "pLblName"), Tr(Text::PlayerName));
    gui::SetText(gui::FindWidget(window, "pLblIp"), Tr(Text::HostIp));
    gui::SetText(gui::FindWidget(window, "pLblPort"), Tr(Text::Port));
    gui::SetText(gui::FindWidget(window, "pMoneyHeaderText"), Tr(Text::Money));
}

void BindNewsPage(void* window) {
    static constexpr gui::ClickHandler kMissionHandlers[kMissions] = {&OnMission<0>, &OnMission<1>, &OnMission<2>};
    static constexpr Text kTitles[kMissions] = {Text::ModeCoop, Text::ModeDuel, Text::ModeCampaign};
    static constexpr Text kStories[kMissions] = {Text::MissionCoop, Text::MissionDuel, Text::MissionCampaign};
    static constexpr const char* kImages[kMissions] = {"hatchet_pirate", "Hammerhead_pirate", "mothership_icon"};
    for (size_t i = 0; i < kChatLines; ++i) {
        g_view.chat[i].Bind(gui::FindWidget(window, ("pChatLine" + std::to_string(i)).c_str()));
    }
    for (size_t i = 0; i < kMissions; ++i) {
        void* card = gui::FindWidget(window, ("pMission" + std::to_string(i)).c_str());
        g_view.missions[i].selection.Bind(gui::FindWidget(card, "pMissionSel"));
        g_view.missions[i].mark.Bind(gui::FindWidget(card, "pMissionMark"));
        gui::SetText(gui::FindWidget(card, "pMissionTitle"), Tr(kTitles[i]));
        gui::SetText(gui::FindWidget(card, "pMissionText"), Tr(kStories[i]));
        gui::SetClickHandler(gui::FindWidget(card, "pMissionButton"), kMissionHandlers[i]);
        gui::Picture picture;
        picture.Bind(gui::FindWidget(card, "pMissionImage"));
        picture.Show(i == 2 ? gui::Art::Ship : gui::Art::Mission, kImages[i]);
    }
    g_view.budgetTitle.Bind(gui::FindWidget(window, "pBudgetTitle"));
    g_view.budgetText.Bind(gui::FindWidget(window, "pBudgetText"));
    g_view.budget.Bind(gui::FindWidget(window, "pBudgetValue"));
    g_view.budgetDown.Bind(gui::FindWidget(window, "pBudgetLeft"), &OnBudget<-1>);
    g_view.budgetUp.Bind(gui::FindWidget(window, "pBudgetRight"), &OnBudget<1>);
    g_view.budgetTitle.Set(Tr(Text::Budget));
    g_view.budgetText.Set(Tr(Text::BudgetStory));
    gui::SetText(gui::ItemLabel(gui::FindWidget(window, "pNewsCaption")), Tr(Text::News));
    gui::SetText(gui::ItemLabel(gui::FindWidget(window, "pMissionCaption")), LocalizedOr("#UI_Missions", "Missions"));
}

}

void OpenPage(Page page) {
    if (g_page == Page::Lobby && !MpSession::GetSnapshot().isActive) StoreFields();
    g_page = page;
}

void ResetToLobbyPage() {
    g_page = Page::Lobby;
}

void BindLobby(void* window) {
    DetectLanguage();
    LoadProfileOnce();
    g_view = LobbyView{};
    BindFields(window);
    BindNavigation(window);
    BindLobbyPage(window);
    BindNewsPage(window);
    BindTeamPage(window);
    BindBasePage(window);
}

void UpdateLobby() {
    const SessionSnapshot session = MpSession::GetSnapshot();
    KeepStarterFleetInSync(session);
    TrackConnection(session);
    const PlayerFleetConfig own = MpSession::GetLocalFleetConfig();
    ShowNavigation(session);
    ShowFields(session);
    switch (g_page) {
    case Page::Team: UpdateTeamPage(own); break;
    case Page::Base: UpdateBasePage(session); break;
    case Page::News: ShowNewsPage(session); break;
    default:         ShowLobbyPage(session, own); break;
    }
    HandleKeys();
}

void OnLobbyMouse(void* widget, const uint32_t* message) {
    if (!message || message[0] != kMouseMessage) return;
    if (g_page == Page::Base) MoveCursorOnBasePage(gui::CursorOf(message));
    if (g_view.focus == kNoField || widget != g_view.edits[g_view.focus]) return;
    if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;
    for (int i = 0; i < kFieldCount; ++i) {
        if (i != g_view.focus && IsActiveField(i) && gui::Contains(g_view.panels[i], gui::CursorOf(message))) {
            FocusField(i);
            return;
        }
    }
}

}
