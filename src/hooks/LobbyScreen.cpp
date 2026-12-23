#include "LobbyScreen.h"

#include "GuiKit.h"
#include "LobbyPages.h"
#include "LobbyText.h"

#include "../core/Logger.h"
#include "../net/ChatFormat.h"
#include "../net/MpSession.h"

#include <MinHook.h>
#include <Windows.h>

#include <algorithm>
#include <array>
#include <string>

namespace swmp::lobby {

namespace {

constexpr uintptr_t kScreenFactory  = 0x004787B0;
constexpr uintptr_t kMainMenuShow   = 0x004FE900;
constexpr uintptr_t kWidgetMessage  = 0x00466C40;
constexpr uintptr_t kScreenVtable   = 0x0064C3F8;

constexpr int32_t kCreditsScreenId    = 0x17;
constexpr int32_t kGameWindowScreenId = 0x0F;
constexpr size_t  kScreenId           = 0x24;
constexpr size_t  kMainMenuItems      = 0x30;
constexpr int     kScreenVtableSlots  = 35;
constexpr int     kScreenUpdateSlot   = 2;
constexpr int     kScreenOpenSlot     = 9;
constexpr int     kScreenCloseSlot    = 10;
constexpr int     kScreenHidesSlot    = 12;
constexpr int     kScreenReopenSlot   = 13;
constexpr int     kScreenLoadSlot     = 34;
constexpr uintptr_t kScreenOpenAddr   = 0x00478490;
constexpr uintptr_t kScreenCloseAddr  = 0x00478540;
constexpr int     kMultiplayerItem    = 5;
constexpr int     kMainMenuItemCount  = 7;
constexpr int     kReopenDelayTicks   = 3;
constexpr size_t  kMissionChatLines   = 3;
constexpr size_t  kMissionChatMaxLen  = 64;
constexpr uint32_t kMissionChatFocusColor = 0xFFC0E0E0;

using ScreenFactoryFn = void*(__thiscall*)(void*, int32_t);
using MainMenuShowFn = int(__thiscall*)(void*);
using WidgetMessageFn = int(__thiscall*)(void*, const uint32_t*);
using ScreenUpdateFn = void(__thiscall*)(void*, float);

ScreenFactoryFn g_createScreen = nullptr;
MainMenuShowFn  g_showMainMenu = nullptr;
WidgetMessageFn g_widgetMessage = nullptr;

bool g_reopenRequested = false;
int  g_ticksUntilReopen = 0;

constexpr const char* kScrPath    = "DATA\\GUI\\SwMpLobby.scr";
constexpr const char* kWindowName = "SwMpLobby";
constexpr const char* kChatScrPath    = "DATA\\GUI\\SwMpChat.scr";
constexpr const char* kChatWindowName = "SwMpChat";
constexpr const char* kChatTextures[] = {
    "DATA\\GUI\\common.def",
    "DATA\\GUI\\panels.def",
};
constexpr const char* kTextureFiles[] = {
    "DATA\\GUI\\common.def",
    "DATA\\GUI\\panels.def",
    "DATA\\GUI\\LevelUp2.def",
    "DATA\\GUI\\Dynamic\\Inventory.def",
    "DATA\\GUI\\Dynamic\\Hangars.def",
    "DATA\\GUI\\Dynamic\\Pilots.def",
};

struct MissionChatView {
    void* edit = nullptr;
    void* panel = nullptr;
    std::array<gui::TextSlot, kMissionChatLines> lines;
};

MissionChatView g_missionChat;
bool g_ignoreScreenPause = false;

void ResetMissionChatView() {
    g_missionChat = MissionChatView{};
}

std::string TruncateMissionChatLine(const std::string& text) {
    if (text.size() <= kMissionChatMaxLen) return text;
    return TruncateUtf8(text, kMissionChatMaxLen - 3) + "...";
}

void RefreshMissionChatLines() {
    const SessionSnapshot session = MpSession::GetSnapshot();
    const size_t shown = (std::min)(kMissionChatLines, session.chat.size());
    const size_t first = session.chat.size() - shown;
    for (size_t i = 0; i < kMissionChatLines; ++i) {
        g_missionChat.lines[i].Set(i < shown ? TruncateMissionChatLine(session.chat[first + i])
                                             : i == 0 ? Tr(Text::ChatHint) : "");
    }
}

bool IsGameWindowInForeground() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

bool WasReturnPressed() {
    static bool wasDown = false;
    const bool down = IsGameWindowInForeground() && (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    const bool pressed = down && !wasDown;
    wasDown = down;
    return pressed;
}

int __fastcall ReturnZero(void*, void*) {
    return 0;
}

struct MissionChatWindow {
    static inline void* vtable[kScreenVtableSlots] = {};

    static int __fastcall Open(void* self, void*) {
        g_ignoreScreenPause = true;
        const int ok = reinterpret_cast<int(__thiscall*)(void*)>(kScreenOpenAddr)(self);
        g_ignoreScreenPause = false;
        return ok;
    }

    static void __fastcall Close(void* self, void*, int flag) {
        g_ignoreScreenPause = true;
        reinterpret_cast<void(__thiscall*)(void*, int)>(kScreenCloseAddr)(self, flag);
    }

    static int __fastcall Load(void* self, void*) {
        DetectLanguage();
        for (const char* file : kChatTextures) {
            if (!gui::LoadTextures(file)) MP_LOG_ERROR("[CHAT] Could not read textures from %s", file);
        }
        void* window = gui::LoadWindow(self, kChatScrPath, kChatWindowName);
        if (!window) {
            MP_LOG_ERROR("[CHAT] Could not load %s", kChatScrPath);
            ResetMissionChatView();
            return 0;
        }
        ResetMissionChatView();
        g_missionChat.edit = gui::FindWidget(window, "pEditMissionChat");
        g_missionChat.panel = gui::FindWidget(window, "pPanelMissionChat");
        for (size_t i = 0; i < kMissionChatLines; ++i) {
            g_missionChat.lines[i].Bind(gui::FindWidget(window, ("pMissionChat" + std::to_string(i)).c_str()));
        }
        gui::SetEnabled(g_missionChat.edit, true);
        gui::SetText(g_missionChat.edit, "");
        gui::SetKeyboardFocus(g_missionChat.edit, true);
        gui::SetPanelColor(g_missionChat.panel, kMissionChatFocusColor);
        RefreshMissionChatLines();
        return 1;
    }

    static void __fastcall Update(void* self, void*, float seconds) {
        reinterpret_cast<ScreenUpdateFn*>(kScreenVtable)[kScreenUpdateSlot](self, seconds);
        RefreshMissionChatLines();
        gui::SetKeyboardFocus(g_missionChat.edit, true);
    }

    static void Attach(void* screen) {
        std::copy_n(reinterpret_cast<void**>(kScreenVtable), kScreenVtableSlots, vtable);
        vtable[kScreenUpdateSlot] = reinterpret_cast<void*>(&Update);
        vtable[kScreenOpenSlot] = reinterpret_cast<void*>(&Open);
        vtable[kScreenCloseSlot] = reinterpret_cast<void*>(&Close);
        vtable[kScreenHidesSlot] = reinterpret_cast<void*>(&ReturnZero);
        vtable[kScreenReopenSlot] = reinterpret_cast<void*>(&ReturnZero);
        vtable[kScreenLoadSlot] = reinterpret_cast<void*>(&Load);
        *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(screen) + kScreenId) = kMissionChatScreenId;
        *static_cast<void***>(screen) = vtable;
    }
};

struct LobbyWindow {
    static inline void* vtable[kScreenVtableSlots] = {};

    static int __fastcall Load(void* self, void*) {
        for (const char* file : kTextureFiles) {
            if (!gui::LoadTextures(file)) MP_LOG_ERROR("[LOBBY] Could not read textures from %s", file);
        }
        void* window = gui::LoadWindow(self, kScrPath, kWindowName);
        if (!window) {
            MP_LOG_ERROR("[LOBBY] Could not load %s", kScrPath);
            return 0;
        }
        BindLobby(window);
        UpdateLobby();
        MP_LOG_INFO("[LOBBY] Opened %s", kWindowName);
        return 1;
    }

    static void __fastcall Update(void* self, void*, float seconds) {
        reinterpret_cast<ScreenUpdateFn*>(kScreenVtable)[kScreenUpdateSlot](self, seconds);
        UpdateLobby();
    }

    static void Attach(void* screen) {
        std::copy_n(reinterpret_cast<void**>(kScreenVtable), kScreenVtableSlots, vtable);
        vtable[kScreenUpdateSlot] = reinterpret_cast<void*>(&Update);
        vtable[kScreenLoadSlot] = reinterpret_cast<void*>(&Load);
        *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(screen) + kScreenId) = kLobbyScreenId;
        *static_cast<void***>(screen) = vtable;
    }
};

void* __fastcall OnCreateScreen(void* list, void*, int32_t id) {
    if (id != kLobbyScreenId && id != kMissionChatScreenId) return g_createScreen(list, id);
    void* screen = g_createScreen(list, kCreditsScreenId);
    if (!screen) return nullptr;
    if (id == kMissionChatScreenId) {
        MissionChatWindow::Attach(screen);
    } else {
        LobbyWindow::Attach(screen);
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
    OnLobbyMouse(widget, message);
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
    ResetToLobbyPage();
    g_reopenRequested = true;
}

bool IsMissionChatOpen() {
    return gui::TopScreenId() == kMissionChatScreenId;
}

bool ShouldIgnoreScreenPause() {
    return g_ignoreScreenPause;
}

void CloseMissionChatIfOpen() {
    if (IsMissionChatOpen()) {
        gui::CloseTopScreen();
    }
    ResetMissionChatView();
}

void Tick() {
    if (g_ticksUntilReopen > 0 && --g_ticksUntilReopen == 0) gui::OpenScreen(kLobbyScreenId);
    const bool returnPressed = WasReturnPressed();
    const int32_t topScreen = gui::TopScreenId();
    if (topScreen != kMissionChatScreenId) {
        g_ignoreScreenPause = false;
        ResetMissionChatView();
    }
    if (topScreen == kGameWindowScreenId &&
        !MpSession::IsHeadlessMatch() &&
        MpSession::IsConnectedAtomic() &&
        returnPressed) {
        gui::OpenScreen(kMissionChatScreenId);
    } else if (topScreen == kMissionChatScreenId) {
        if (!MpSession::IsConnectedAtomic()) {
            CloseMissionChatIfOpen();
            return;
        }
        if (returnPressed) {
            const std::string text = SanitizeChatText(gui::GetText(g_missionChat.edit), 191);
            if (!text.empty()) {
                MpSession::RequestSendChat(text);
            }
            CloseMissionChatIfOpen();
        }
    }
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
