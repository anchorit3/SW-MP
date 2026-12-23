#include "MpHooksInternal.h"
#include "LobbyScreen.h"
#include "LobbyText.h"
#include "../core/Logger.h"
#include "../core/TextEncoding.h"
#include "../net/MpSession.h"

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace swmp::hooks_detail {

bool ReadLocMapEntrySEH(const char* upperKey, char* outBuf, size_t outBufSize) {
    if (!outBuf || outBufSize == 0) return false;
    outBuf[0] = '\0';
    __try {
        auto fnGetLoc = reinterpret_cast<FnGetLocManager>(kAddrGetLocManager);
        void* locMgr = fnGetLoc ? fnGetLoc() : nullptr;
        if (!locMgr) return false;

        auto fnStrCtor  = reinterpret_cast<FnEngineStrCtor>(kAddrEngineStrCtor);
        auto fnStrDtor  = reinterpret_cast<FnEngineStrDtor>(kAddrEngineStrDtor);
        auto fnKeyCtor  = reinterpret_cast<FnLocKeyCtor>(kAddrLocKeyCtor);
        auto fnKeyDtor  = reinterpret_cast<FnLocKeyDtor>(kAddrLocKeyDtor);
        auto fnMapFind  = reinterpret_cast<FnLocMapFind>(kAddrLocMapFind);

        alignas(8) uint8_t keyStrBuf[0x24] = {};
        void* internKey = nullptr;
        fnStrCtor(keyStrBuf, upperKey);
        fnKeyCtor(&internKey, keyStrBuf);

        void* mapPtr = reinterpret_cast<uint8_t*>(locMgr) + 0x34;
        void* endNode = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(locMgr) + 0x3C);
        void* iter = nullptr;
        fnMapFind(mapPtr, &iter, &internKey);

        fnKeyDtor(&internKey);
        fnStrDtor(keyStrBuf);

        if (!iter || iter == endNode) {
            return false;
        }

        const char* val = *reinterpret_cast<const char* const*>(reinterpret_cast<const uint8_t*>(iter) + 0x0C + 0x1C);
        if (!val || !val[0]) {
            return false;
        }
        std::strncpy(outBuf, val, outBufSize - 1);
        outBuf[outBufSize - 1] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outBuf[0] = '\0';
        return false;
    }
}

bool CacheOriginalPauseHudLabels() {
    if (g_origPauseLocCached) return true;
    char buf[256] = {};
    if (!ReadLocMapEntrySEH(kPauseLocKeys[0], buf, sizeof(buf))) {
        return false;
    }
    g_origPauseLoc[0] = buf;
    for (size_t i = 1; i < 3; ++i) {
        if (ReadLocMapEntrySEH(kPauseLocKeys[i], buf, sizeof(buf))) {
            g_origPauseLoc[i] = buf;
        }
    }
    g_origPauseLocCached = true;
    return true;
}

void UpdatePauseHudAttribution(const char* actorUtf8) {
    if (!actorUtf8 || !actorUtf8[0]) return;
    if (!CacheOriginalPauseHudLabels()) return;
    const std::string actorCp = Utf8ToCp1250(actorUtf8);
    for (size_t i = 0; i < 3; ++i) {
        if (g_origPauseLoc[i].empty()) continue;
        const std::string updated = g_origPauseLoc[i] + " (" + actorCp + ")";
        PatchLocMapEntrySEH(kPauseLocKeys[i], updated.c_str());
    }
    g_pauseLocAttributed = true;
}

void __fastcall Hook_SetPause(void* ecx, void*, int32_t mode) {
    g_worldMgr = ecx;
    if (lobby::ShouldIgnoreScreenPause()) {
        return;
    }
    if (g_applyingRemotePause) {
        g_currentPauseMode.store(mode, std::memory_order_release);
        g_origSetPause(ecx, mode);
        return;
    }
    if (mode == g_currentPauseMode.load(std::memory_order_acquire)) {
        g_origSetPause(ecx, mode);
        return;
    }

    int32_t targetMode = mode;
    std::string actor;
    if (!MpSession::OnLocalPauseRequested(mode, targetMode, actor)) {
        return;
    }
    if (!actor.empty()) {
        UpdatePauseHudAttribution(actor.c_str());
    } else {
        MpHooks::RestorePauseHudLabels();
    }
    g_currentPauseMode.store(targetMode, std::memory_order_release);
    g_origSetPause(ecx, targetMode);
}

void EnforceArenaNoCampaignUiFlagSEH() {
    __try {
        void* wm = ResolveWorldManager();
        if (!wm) return;
        // Keep Hangar enabled (0) so 'B' key and HUD Hangar button work in MP.
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(wm) + 0x1B4) = 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetWidgetVisibleSEH(void* widget, int32_t visible) {
    __try {
        if (!widget) return;
        void** vtbl = *reinterpret_cast<void***>(widget);
        if (!vtbl || !vtbl[11]) return; // +0x2C
        reinterpret_cast<FnWidgetSetVisible>(vtbl[11])(widget, visible);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SwitchBaseWindowTabSEH(void* baseWin, int32_t tabId) {
    __try {
        if (!baseWin) return;
        void* tabIf = reinterpret_cast<uint8_t*>(baseWin) + 0x44;
        void** vtbl = *reinterpret_cast<void***>(tabIf);
        if (!vtbl || !vtbl[1]) return; // +0x04
        reinterpret_cast<FnSwitchBaseTab>(vtbl[1])(tabIf, tabId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int32_t ReadTopScreenIdSEH(void* uiStack) {
    __try {
        if (!uiStack) return -1;
        void* topNode = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(uiStack) + 0x04);
        if (!topNode) return -1;
        void* screenPtr = *reinterpret_cast<void* const*>(topNode);
        if (!screenPtr) return -1;
        return *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(screenPtr) + 0x24);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

void* __fastcall Hook_PushScreen(void* ecx, void*, int32_t screenId, int32_t flag) {
    g_uiScreenStack = ecx;
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) && screenId == kScreenIdBaseHangar) {
        g_baseHangarOpen.store(true, std::memory_order_release);
        if (g_dockedAtShopStation.load(std::memory_order_acquire)) {
            MpHooks::SnapshotStationStock();
        }
    }
    return g_origPushScreen(ecx, screenId, flag);
}

int __fastcall Hook_PopScreen(void* ecx, void*, int32_t flag) {
    g_uiScreenStack = ecx;
    const int32_t topScreenId = ReadTopScreenIdSEH(ecx);
    const int ret = g_origPopScreen(ecx, flag);
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire) && topScreenId == kScreenIdBaseHangar) {
        g_baseHangarOpen.store(false, std::memory_order_release);
        const bool wasDockedAtShop = g_dockedAtShopStation.exchange(false, std::memory_order_acq_rel);
        g_activeBaseWindow2 = nullptr;
        MpSession::OnLocalHangarClosed(wasDockedAtShop);
    }
    return ret;
}

int __fastcall Hook_BaseWindow2Init(void* ecx, void*) {
    const int ret = g_origBaseWindow2Init(ecx);
    g_activeBaseWindow2 = ecx;
    if (g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        auto* bytes = reinterpret_cast<uint8_t*>(ecx);
        void* btTabShop        = *reinterpret_cast<void**>(bytes + 0xD4);
        void* btTabBlackMarket = *reinterpret_cast<void**>(bytes + 0xD8);
        void* pWinBut          = *reinterpret_cast<void**>(bytes + 0xDC);
        void* bWinNext         = *reinterpret_cast<void**>(bytes + 0xE0);
        void* bWinPrev         = *reinterpret_cast<void**>(bytes + 0xE4);

        // Missions, Black Market, and Campaign navigation must remain hidden in MP.
        SetWidgetVisibleSEH(btTabBlackMarket, 0);
        SetWidgetVisibleSEH(pWinBut, 0);
        SetWidgetVisibleSEH(bWinNext, 0);
        SetWidgetVisibleSEH(bWinPrev, 0);

        const bool showShop = g_dockedAtShopStation.load(std::memory_order_acquire) &&
                              (FindCarcassByExactNameSEH("MP_SHOP_STATION") != nullptr);
        SetWidgetVisibleSEH(btTabShop, showShop ? 1 : 0);
    }
    return ret;
}

bool PatchLocMapEntrySEH(const char* upperKey, const char* textCp1250) {
    __try {
        auto fnGetLoc = reinterpret_cast<FnGetLocManager>(kAddrGetLocManager);
        void* locMgr = fnGetLoc ? fnGetLoc() : nullptr;
        if (!locMgr) return false;

        auto fnStrCtor   = reinterpret_cast<FnEngineStrCtor>(kAddrEngineStrCtor);
        auto fnStrDtor   = reinterpret_cast<FnEngineStrDtor>(kAddrEngineStrDtor);
        auto fnStrAssign = reinterpret_cast<FnEngineStrAssign>(kAddrEngineStrAssign);
        auto fnKeyCtor   = reinterpret_cast<FnLocKeyCtor>(kAddrLocKeyCtor);
        auto fnKeyDtor   = reinterpret_cast<FnLocKeyDtor>(kAddrLocKeyDtor);
        auto fnMapFind   = reinterpret_cast<FnLocMapFind>(kAddrLocMapFind);

        alignas(8) uint8_t keyStrBuf[0x24] = {};
        void* internKey = nullptr;
        fnStrCtor(keyStrBuf, upperKey);
        fnKeyCtor(&internKey, keyStrBuf);

        void* mapPtr = reinterpret_cast<uint8_t*>(locMgr) + 0x34;
        void* endNode = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(locMgr) + 0x3C);
        void* iter = nullptr;
        fnMapFind(mapPtr, &iter, &internKey);

        fnKeyDtor(&internKey);
        fnStrDtor(keyStrBuf);

        if (!iter || iter == endNode) {
            return false;
        }

        void* valStr = reinterpret_cast<uint8_t*>(iter) + 0x0C;
        fnStrAssign(valStr, textCp1250);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PatchLocMapEntry(const char* upperKey, const char* polishUtf8, const char* englishFallback) {
    const std::string text = Utf8ToCp1250(lobby::IsPolish() ? polishUtf8 : englishFallback);
    return PatchLocMapEntrySEH(upperKey, text.c_str());
}

void EnsureLobbyMenuLocPatched() {
    if (g_lobbyMenuLocPatched) return;
    lobby::DetectLanguage();
    const bool ok1 = PatchLocMapEntry("#UI_QUITTOMENU", "Wyjdź do lobby", "Quit to lobby");
    const bool ok2 = PatchLocMapEntry("#UI_QUITTOMENUHINT", "Wyjdź do lobby multiplayer", "Quit to multiplayer lobby");
    const bool ok3 = PatchLocMapEntry("#UI_DIALOGRETTOMAINMENU", "Wrócić do lobby?", "Return to lobby?");
    if (ok1 || ok2 || ok3) {
        g_lobbyMenuLocPatched = true;
        MP_LOG_INFO("[UI] Patched InGameMenu Quit-to-Lobby labels (menu=%d hint=%d dlg=%d)",
                    ok1 ? 1 : 0, ok2 ? 1 : 0, ok3 ? 1 : 0);
    }
}

static void OutputToScreenLogSEH(const char* cp1250, float durationSec) {
    if (!cp1250 || !cp1250[0]) return;
    __try {
        void* root = *reinterpret_cast<void* const*>(kAddrGlobalRoot);
        if (!root) return;
        void* iface = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(root) + 4);
        if (!iface) return;
        using FnOutputToScreenLog = void(__thiscall*)(void*, const char*, float);
        reinterpret_cast<FnOutputToScreenLog>(kAddrOutputToScreenLog)(iface, cp1250, durationSec);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

bool MpHooks::ApplyRemotePause(int32_t mode, const char* actorName) {
    if (!g_installed || !g_origSetPause || mode < 0 || mode > 3) {
        return false;
    }
    void* wm = ResolveWorldManager();
    if (!wm) {
        MP_LOG_ERROR("ApplyRemotePause(%d): WorldManager not initialized yet", mode);
        return false;
    }

    if (actorName && actorName[0]) {
        UpdatePauseHudAttribution(actorName);
    }
    g_applyingRemotePause = true;
    g_currentPauseMode.store(mode, std::memory_order_release);
    g_origSetPause(wm, mode);
    g_applyingRemotePause = false;
    return true;
}

void MpHooks::ShowInGameMessage(const std::string& utf8Text, float durationSec) {
    if (utf8Text.empty()) return;
    std::string clean = utf8Text;
    std::replace(clean.begin(), clean.end(), '|', '/');
    const size_t first = clean.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    const size_t last = clean.find_last_not_of(" \t\r\n");
    clean = clean.substr(first, last - first + 1);
    if (clean.empty()) return;
    const std::string cp1250 = Utf8ToCp1250(clean);
    if (!cp1250.empty()) {
        OutputToScreenLogSEH(cp1250.c_str(), durationSec);
    }
}

void MpHooks::RestorePauseHudLabels() {
    if (!g_pauseLocAttributed || !g_origPauseLocCached) return;
    for (size_t i = 0; i < 3; ++i) {
        if (!g_origPauseLoc[i].empty()) {
            PatchLocMapEntrySEH(kPauseLocKeys[i], g_origPauseLoc[i].c_str());
        }
    }
    g_pauseLocAttributed = false;
}

int32_t MpHooks::GetCurrentPauseMode() {
    return g_currentPauseMode.load(std::memory_order_acquire);
}

} // namespace swmp
