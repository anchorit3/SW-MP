#include "LobbyScreen.h"

#include "GuiKit.h"
#include "LobbyModel.h"
#include "LobbyText.h"

#include "../core/Logger.h"
#include "../game/HangarCatalog.h"
#include "../net/MpSession.h"

#include <MinHook.h>
#include <WinSock2.h>
#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>

namespace swmp::lobby {

namespace {

constexpr uintptr_t kScreenFactory  = 0x004787B0;
constexpr uintptr_t kMainMenuShow   = 0x004FE900;
constexpr uintptr_t kWidgetMessage  = 0x00466C40;
constexpr uintptr_t kScreenVtable   = 0x0064C3F8;

constexpr int32_t kCreditsScreenId    = 0x17;
constexpr size_t  kScreenId           = 0x24;
constexpr size_t  kMainMenuItems      = 0x30;
constexpr int     kScreenVtableSlots  = 35;
constexpr int     kScreenUpdateSlot   = 2;
constexpr int     kScreenLoadSlot     = 34;
constexpr int     kMultiplayerItem    = 5;
constexpr int     kMainMenuItemCount  = 7;
constexpr uint32_t kMouseMessage      = 0x6005;
constexpr uint32_t kFocusedFieldColor = 0xFFC0E0E0;
constexpr uint32_t kIdleFieldColor    = 0xFF408080;
constexpr int     kNoField            = -1;
constexpr int     kReopenDelayTicks   = 3;

enum Action { kHost, kJoin, kDisconnect, kMode, kBudget, kFleet, kReady, kStart, kBack, kActionCount };
enum EditField { kNameField, kIpField, kPortField, kChatField, kFieldCount };
constexpr int kChatLines = 2;

using ScreenFactoryFn = void*(__thiscall*)(void*, int32_t);
using MainMenuShowFn = int(__thiscall*)(void*);
using WidgetMessageFn = int(__thiscall*)(void*, const uint32_t*);
using ScreenUpdateFn = void(__thiscall*)(void*, float);

ScreenFactoryFn g_createScreen = nullptr;
MainMenuShowFn  g_showMainMenu = nullptr;
WidgetMessageFn g_widgetMessage = nullptr;

struct PlayerCard {
    gui::TextSlot title;
    gui::TextSlot fleet;
    gui::TextSlot ready;
    gui::TextSlot notReady;
};

struct LobbyView {
    std::array<void*, kFieldCount>          edits{};
    std::array<void*, kFieldCount>          panels{};
    std::array<gui::MenuItem, kActionCount> actions;
    PlayerCard    you;
    PlayerCard    partner;
    gui::TextSlot status;
    gui::TextSlot detail;
    gui::TextSlot nextStep;
    std::array<gui::TextSlot, kChatLines> chat;
    int           focus = kNoField;
    int           firstField = kNoField;
    int           fieldCount = 0;
};

LobbyView g_view;
bool      g_wasActive = false;
bool      g_connectionLost = false;
bool      g_disconnectRequested = false;
bool      g_reopenRequested = false;
int       g_ticksUntilReopen = 0;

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
    if (session.isConnected) {
        SetActiveFields(kChatField, 1);
    } else if (session.isActive) {
        SetActiveFields(kNoField, 0);
    } else {
        SetActiveFields(kNameField, kChatField);
    }
    gui::SetVisible(g_view.panels[kChatField], session.isConnected);
}

void StoreFields() {
    const std::string name = gui::GetText(g_view.edits[kNameField]);
    const std::string ip = gui::GetText(g_view.edits[kIpField]);
    const int port = std::atoi(gui::GetText(g_view.edits[kPortField]).c_str());
    SetConnectionFields(name.empty() ? "Player" : name, ip.empty() ? "127.0.0.1" : ip,
                        static_cast<uint16_t>(std::clamp(port, 1024, 65535)));
    SaveProfile();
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
    MpSession::RequestDisconnect();
}

void __cdecl OnMode(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (!CanChangeRules(session)) return;
    SetMatchRules(session.budgetCredits, session.customMode == ArenaPreset::DuelCustomHangar
                                             ? ArenaPreset::CoopCustomHangar
                                             : ArenaPreset::DuelCustomHangar);
}

void __cdecl OnBudget(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (!CanChangeRules(session)) return;
    const auto* end = kBudgetPresets + kBudgetPresetCount;
    const auto* next = std::upper_bound(kBudgetPresets, end, session.budgetCredits);
    SetMatchRules(next == end ? kBudgetPresets[0] : *next, session.customMode);
}

void __cdecl OnFleet(void*) {
    StoreFields();
    gui::OpenScreen(kFleetScreenId);
}

void __cdecl OnReady(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (session.isConnected && !HasVersionMismatch(session)) MpSession::RequestSetReady(!session.localReady);
}

void __cdecl OnStart(void*) {
    const SessionSnapshot session = MpSession::GetSnapshot();
    if (HasVersionMismatch(session)) return;
    MpSession::RequestLaunchCustomMatch(session.customMode);
}

std::string LocalAddress() {
    char host[256] = {};
    if (gethostname(host, sizeof(host)) != 0) return {};
    const hostent* entry = gethostbyname(host);
    if (!entry || entry->h_addrtype != AF_INET) return {};
    std::string addresses;
    for (char** address = entry->h_addr_list; *address; ++address) {
        const std::string text = inet_ntoa(*reinterpret_cast<const in_addr*>(*address));
        if (text.rfind("127.", 0) == 0) continue;
        if (!addresses.empty()) addresses += ", ";
        addresses += text;
    }
    return addresses;
}

const char* ModeName(ArenaPreset mode) {
    return Tr(mode == ArenaPreset::DuelCustomHangar ? Text::ModeDuel : Text::ModeCoop);
}

std::string Labelled(Text label, const std::string& value) {
    return std::string(Tr(label)) + ": " + value;
}

std::string FleetSummary(uint8_t pilots, uint32_t spent) {
    return Labelled(Text::Pilots, std::to_string(pilots)) + ", " + Credits(spent);
}

void ShowReadiness(PlayerCard& card, bool shown, bool ready, bool overBudget) {
    card.ready.Set(shown && ready ? Tr(Text::StateReady) : "");
    card.notReady.Set(shown && !ready ? Tr(overBudget ? Text::StateOverBudget : Text::StateNotReady) : "");
}

void ShowPlayers(const SessionSnapshot& session) {
    const std::string ownName = session.isActive ? session.playerName : gui::GetText(g_view.edits[kNameField]);
    g_view.you.title.Set(Labelled(Text::You, ownName));
    g_view.you.fleet.Set(FleetSummary(session.localActivePilots, session.localSpent));
    ShowReadiness(g_view.you, session.isConnected || IsOverBudget(session), session.localReady, IsOverBudget(session));

    const bool present = session.isConnected && session.hasRemoteFleet;
    g_view.partner.title.Set(Labelled(Text::Partner, present ? session.remotePlayerName : Tr(Text::PartnerWaiting)));
    g_view.partner.fleet.Set(present ? FleetSummary(session.remoteActivePilots, session.remoteSpent) : "");
    ShowReadiness(g_view.partner, present, session.remoteReady, session.remoteSpent > session.budgetCredits);
}

Text StatusText(const SessionSnapshot& session) {
    if (session.isConnected) return Text::StatusConnected;
    if (session.isActive) return session.isHost ? Text::StatusHosting : Text::StatusConnecting;
    return g_connectionLost ? Text::StatusFailed : Text::StatusIdle;
}

std::string NextStep(const SessionSnapshot& session) {
    if (HasVersionMismatch(session)) return Tr(Text::VersionMismatch);
    if (!session.isConnected) return {};
    if (IsOverBudget(session)) return Tr(Text::NextFixBudget);
    if (!session.localReady) return Tr(session.partnerLeftMatch ? Text::PartnerLeft : Text::NextReady);
    if (!session.remoteReady) return Tr(Text::NextWaitPartner);
    return Tr(session.isHost ? Text::NextStart : Text::NextWaitHost);
}

void ShowStatus(const SessionSnapshot& session) {
    static std::string address;
    const bool waitingAsHost = session.isActive && session.isHost && !session.isConnected;
    if (!waitingAsHost) {
        address.clear();
    } else if (address.empty()) {
        address = LocalAddress();
        if (address.empty()) address = "?";
    }
    std::string detail;
    if (waitingAsHost) detail = Labelled(Text::YourAddress, address) + ", port " + std::to_string(session.port);
    if (session.isConnected) detail = "Ping: " + std::to_string(session.rttMs) + " ms";
    g_view.status.Set(Tr(StatusText(session)));
    g_view.detail.Set(detail);
    g_view.nextStep.Set(NextStep(session));
}

void ShowActions(const SessionSnapshot& session) {
    auto& actions = g_view.actions;
    const bool compatible = session.isConnected && !HasVersionMismatch(session);
    actions[kHost].SetCaption(Tr(Text::Host));
    actions[kHost].SetEnabled(!session.isActive);
    actions[kJoin].SetCaption(Tr(Text::Join));
    actions[kJoin].SetEnabled(!session.isActive);
    actions[kDisconnect].SetCaption(Tr(session.isActive && !session.isConnected ? Text::Cancel : Text::Disconnect));
    actions[kDisconnect].SetEnabled(session.isActive);
    actions[kMode].SetCaption(Labelled(Text::Mode, ModeName(session.customMode)));
    actions[kMode].SetEnabled(CanChangeRules(session));
    actions[kBudget].SetCaption(Labelled(Text::Budget, Credits(session.budgetCredits)));
    actions[kBudget].SetEnabled(CanChangeRules(session));
    actions[kFleet].SetCaption(Tr(Text::EditFleet));
    actions[kReady].SetCaption(Tr(session.localReady ? Text::NotReady : Text::Ready));
    actions[kReady].SetEnabled(compatible && (session.localReady || !IsOverBudget(session)));
    actions[kStart].SetCaption(Tr(Text::Start));
    actions[kStart].SetEnabled(compatible && session.isHost && session.localReady && session.remoteReady);
    actions[kBack].SetCaption(Tr(Text::Back));
}

void TrackConnection(const SessionSnapshot& session) {
    if (g_wasActive && !session.isActive) {
        g_connectionLost = !g_disconnectRequested;
        g_disconnectRequested = false;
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
    const std::string text = gui::GetText(g_view.edits[kChatField]);
    if (text.find_first_not_of(' ') == std::string::npos) return;
    MpSession::RequestSendChat(text);
    gui::SetText(g_view.edits[kChatField], "");
    FocusField(kChatField);
}

void HandleKeys() {
    if (WasKeyPressed<VK_TAB>() && g_view.fieldCount > 1) {
        FocusField(g_view.firstField + (g_view.focus - g_view.firstField + 1) % g_view.fieldCount);
    }
    if (WasKeyPressed<VK_RETURN>() && g_view.focus == kChatField) SendChat();
}

void ShowChat(const SessionSnapshot& session) {
    for (size_t i = 0; i < g_view.chat.size(); ++i) {
        const bool present = session.isConnected && i < session.chat.size();
        const bool hint = session.isConnected && session.chat.empty() && i + 1 == g_view.chat.size();
        g_view.chat[i].Set(present ? session.chat[i] : hint ? Tr(Text::ChatHint) : "");
    }
}

void UpdateLobby() {
    const SessionSnapshot session = MpSession::GetSnapshot();
    KeepStarterFleetInSync(session);
    TrackConnection(session);
    ShowFields(session);
    ShowActions(session);
    ShowStatus(session);
    ShowPlayers(session);
    ShowChat(session);
    HandleKeys();
}

void BindCard(PlayerCard& card, void* window, const std::string& prefix) {
    card.title.Bind(gui::FindWidget(window, (prefix + "Title").c_str()));
    card.fleet.Bind(gui::FindWidget(window, (prefix + "Fleet").c_str()));
    card.ready.Bind(gui::FindWidget(window, (prefix + "Ready").c_str()));
    card.notReady.Bind(gui::FindWidget(window, (prefix + "NotReady").c_str()));
}

void BindLobby(void* window) {
    static constexpr const char* kEditNames[kFieldCount] = {"pEditName", "pEditIp", "pEditPort", "pEditChat"};
    static constexpr const char* kPanelNames[kFieldCount] = {"pPanelName", "pPanelIp", "pPanelPort", "pPanelChat"};
    static constexpr gui::ClickHandler kHandlers[kActionCount] = {
        &OnHost, &OnJoin, &OnDisconnect, &OnMode, &OnBudget, &OnFleet, &OnReady, &OnStart, nullptr};

    DetectLanguage();
    LoadProfileOnce();
    g_view = LobbyView{};
    for (int i = 0; i < kFieldCount; ++i) {
        g_view.edits[i] = gui::FindWidget(window, kEditNames[i]);
        g_view.panels[i] = gui::FindWidget(window, kPanelNames[i]);
        gui::SetEnabled(g_view.edits[i], true);
    }
    gui::SetText(g_view.edits[kNameField], Profile().playerName);
    gui::SetText(g_view.edits[kIpField], Profile().targetIp);
    gui::SetText(g_view.edits[kPortField], std::to_string(Profile().port));

    void* menu = gui::FindWidget(window, "pMenuLobby");
    for (int i = 0; i < kActionCount; ++i) g_view.actions[i].Bind(menu, i, kHandlers[i]);
    BindCard(g_view.you, window, "pYou");
    BindCard(g_view.partner, window, "pPartner");
    g_view.status.Bind(gui::FindWidget(window, "pStatus"));
    g_view.detail.Bind(gui::FindWidget(window, "pDetail"));
    for (size_t i = 0; i < g_view.chat.size(); ++i) {
        g_view.chat[i].Bind(gui::FindWidget(window, ("pChatLine" + std::to_string(i)).c_str()));
    }
    g_view.nextStep.Bind(gui::FindWidget(window, "pNextStep"));

    gui::SetText(gui::FindWidget(window, "pTitle"), Tr(Text::Title));
    gui::SetText(gui::FindWidget(window, "pLblName"), Tr(Text::PlayerName));
    gui::SetText(gui::FindWidget(window, "pLblIp"), Tr(Text::HostIp));
    gui::SetText(gui::FindWidget(window, "pLblPort"), Tr(Text::Port));
    gui::SetText(gui::FindWidget(window, "pHint"), Tr(Text::HintEdit));
}

const ScreenDefinition& LobbyDefinition() {
    static constexpr ScreenDefinition definition{"DATA\\GUI\\SwMpLobby.scr", "SwMpLobby", &BindLobby, &UpdateLobby};
    return definition;
}

template <const ScreenDefinition& (*Definition)()>
struct NativeScreen {
    static inline void* vtable[kScreenVtableSlots] = {};

    static int __fastcall Load(void* self, void*) {
        const ScreenDefinition& definition = Definition();
        void* window = gui::LoadWindow(self, definition.scrPath, definition.windowName);
        if (!window) {
            MP_LOG_ERROR("[LOBBY] Could not load %s", definition.scrPath);
            return 0;
        }
        definition.bind(window);
        definition.update();
        MP_LOG_INFO("[LOBBY] Opened %s", definition.windowName);
        return 1;
    }

    static void __fastcall Update(void* self, void*, float seconds) {
        reinterpret_cast<ScreenUpdateFn*>(kScreenVtable)[kScreenUpdateSlot](self, seconds);
        Definition().update();
    }

    static void Attach(void* screen, int32_t id) {
        std::copy_n(reinterpret_cast<void**>(kScreenVtable), kScreenVtableSlots, vtable);
        vtable[kScreenUpdateSlot] = reinterpret_cast<void*>(&Update);
        vtable[kScreenLoadSlot] = reinterpret_cast<void*>(&Load);
        *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(screen) + kScreenId) = id;
        *static_cast<void***>(screen) = vtable;
    }
};

void* __fastcall OnCreateScreen(void* list, void*, int32_t id) {
    if (id != kLobbyScreenId && id != kFleetScreenId) return g_createScreen(list, id);
    void* screen = g_createScreen(list, kCreditsScreenId);
    if (!screen) return nullptr;
    if (id == kLobbyScreenId) {
        NativeScreen<&LobbyDefinition>::Attach(screen, id);
    } else {
        NativeScreen<&FleetScreen>::Attach(screen, id);
    }
    return screen;
}

void __cdecl OnMultiplayer(void*) {
    gui::OpenScreen(kLobbyScreenId);
}

int __fastcall OnShowMainMenu(void* screen, void*) {
    const int result = g_showMainMenu(screen);
    void* menu = *reinterpret_cast<void**>(static_cast<uint8_t*>(screen) + kMainMenuItems);
    if (gui::ItemCount(menu) != kMainMenuItemCount) {
        MP_LOG_ERROR("[LOBBY] The main menu has no Multiplayer item; is DATA\\GUI\\MainMenu2.scr installed?");
        return result;
    }
    gui::SetClickHandler(gui::ItemAt(menu, kMultiplayerItem), &OnMultiplayer);
    gui::SetClickHandler(gui::ItemAt(menu, kMainMenuItemCount - 1), nullptr);
    if (g_reopenRequested) g_ticksUntilReopen = kReopenDelayTicks;
    g_reopenRequested = false;
    MP_LOG_INFO("[LOBBY] Main menu 'Multiplayer' item attached (idx=%d)", kMultiplayerItem);
    return result;
}

int __fastcall OnWidgetMessage(void* widget, void*, const uint32_t* message) {
    if (message && message[0] == kMouseMessage && g_view.focus != kNoField && widget == g_view.edits[kNameField] &&
        (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
        for (int i = 0; i < kFieldCount; ++i) {
            if (i != g_view.focus && IsActiveField(i) && gui::IsMouseInside(g_view.panels[i], message)) {
                FocusField(i);
                break;
            }
        }
    }
    return g_widgetMessage(widget, message);
}

template <typename Function>
bool Hook(uintptr_t address, void* detour, Function& original, const char* name) {
    const MH_STATUS status = MH_CreateHook(reinterpret_cast<void*>(address), detour, reinterpret_cast<void**>(&original));
    if (status == MH_OK) return true;
    MP_LOG_ERROR("[LOBBY] Could not hook %s (%d)", name, static_cast<int>(status));
    return false;
}

}

void ReopenAfterMatch() {
    g_reopenRequested = true;
}

void Tick() {
    if (g_ticksUntilReopen > 0 && --g_ticksUntilReopen == 0) gui::OpenScreen(kLobbyScreenId);
}

bool CreateHooks() {
    bool ok = Hook(kScreenFactory, reinterpret_cast<void*>(&OnCreateScreen), g_createScreen, "ScreenList::Create");
    ok &= Hook(kMainMenuShow, reinterpret_cast<void*>(&OnShowMainMenu), g_showMainMenu, "GameMainMenu2::Show");
    ok &= Hook(kWidgetMessage, reinterpret_cast<void*>(&OnWidgetMessage), g_widgetMessage, "GUIVisual::OnMessage");
    return ok;
}

void RemoveHooks() {
    for (uintptr_t address : {kScreenFactory, kMainMenuShow, kWidgetMessage}) {
        MH_DisableHook(reinterpret_cast<void*>(address));
    }
}

}
