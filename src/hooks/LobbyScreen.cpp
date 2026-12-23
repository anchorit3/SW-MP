#include "LobbyScreen.h"

#include "GuiKit.h"
#include "LobbyPages.h"

#include "../core/Logger.h"

#include <MinHook.h>
#include <Windows.h>

#include <algorithm>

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
constexpr int     kReopenDelayTicks   = 3;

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
constexpr const char* kTextureFiles[] = {
    "DATA\\GUI\\common.def",
    "DATA\\GUI\\panels.def",
    "DATA\\GUI\\LevelUp2.def",
    "DATA\\GUI\\Dynamic\\Inventory.def",
    "DATA\\GUI\\Dynamic\\Hangars.def",
    "DATA\\GUI\\Dynamic\\Pilots.def",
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
    if (id != kLobbyScreenId) return g_createScreen(list, id);
    void* screen = g_createScreen(list, kCreditsScreenId);
    if (!screen) return nullptr;
    LobbyWindow::Attach(screen);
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
