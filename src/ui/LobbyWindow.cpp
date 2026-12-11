#include "LobbyWindow.h"
#include "HangarWindow.h"
#include "../net/MpSession.h"
#include "../net/Protocol.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace swmp {

namespace {

constexpr int kIdNameEdit      = 101;
constexpr int kIdIpEdit        = 102;
constexpr int kIdPortEdit      = 103;
constexpr int kIdBtnHost       = 104;
constexpr int kIdBtnJoin       = 105;
constexpr int kIdBtnDisc       = 106;
constexpr int kIdBtnToggleSync = 116;
constexpr int kIdBtnSpawnArena = 117;
constexpr int kIdPresetCombo   = 118;
constexpr int kIdMatchBanner   = 119;
constexpr int kIdBtnOpenHangar = 120;
constexpr int kIdStatusNetLbl  = 107;
constexpr int kIdStatusGameLbl = 115;
constexpr int kIdBtnPause      = 108;
constexpr int kIdBtnSpeed1     = 109;
constexpr int kIdBtnSpeed2     = 110;
constexpr int kIdBtnSpeed4     = 111;
constexpr int kIdLogEdit       = 112;
constexpr int kIdChatEdit      = 113;
constexpr int kIdBtnSend       = 114;
constexpr UINT_PTR kTimerId = 1;

HANDLE g_uiThread = nullptr;
DWORD  g_uiThreadId = 0;
HWND   g_hwnd = nullptr;
HFONT  g_font = nullptr;
HFONT  g_boldFont = nullptr;
WNDPROC g_origChatProc = nullptr;
std::atomic<bool> g_stopping{false};
uint64_t g_lastLogRevision = 0;

std::string ReadDlgText(HWND parent, int ctrlId) {
    char buf[256] = {};
    GetDlgItemTextA(parent, ctrlId, buf, sizeof(buf));
    return std::string(buf);
}

int ReadEnvInt(const char* name, int fallback) {
    char buf[64] = {};
    const DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) {
        return std::atoi(buf);
    }
    return fallback;
}

void SendChatFromInput(HWND parent) {
    const std::string text = ReadDlgText(parent, kIdChatEdit);
    if (!text.empty()) {
        MpSession::RequestSendChat(text);
        SetDlgItemTextA(parent, kIdChatEdit, "");
    }
}

LRESULT CALLBACK ChatEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        SendChatFromInput(GetParent(hwnd));
        return 0;
    }
    if (msg == WM_CHAR && wParam == '\r') {
        return 0;
    }
    return CallWindowProcA(g_origChatProc, hwnd, msg, wParam, lParam);
}

void RefreshUi(HWND hwnd) {
    const SessionSnapshot snap = MpSession::GetSnapshot();

    const char* roleStr = "Idle";
    if (snap.isActive) {
        if (snap.isHost) {
            roleStr = snap.isConnected ? "Hosting (Connected)" : "Hosting (Waiting)";
        } else {
            roleStr = snap.isConnected ? "Client (Connected)" : "Client (Connecting)";
        }
    }

    char netBuf[192] = {};
    if (snap.arenaMode && snap.coopMode) {
        std::snprintf(netBuf, sizeof(netBuf),
                      "%s | Peers: %u | RTT: %u ms | Sync: %s | CO-OP Wave %u/%u",
                      roleStr, snap.peerCount, snap.rttMs, snap.syncEnabled ? "ON" : "OFF",
                      snap.coopWave, snap.coopMaxWaves);
    } else if (snap.arenaMode) {
        std::snprintf(netBuf, sizeof(netBuf),
                      "%s | Peers: %u | RTT: %u ms | Sync: %s | Round #%u | Series %u : %u",
                      roleStr, snap.peerCount, snap.rttMs, snap.syncEnabled ? "ON" : "OFF",
                      snap.arenaSeq, snap.p1Wins, snap.p2Wins);
    } else {
        std::snprintf(netBuf, sizeof(netBuf),
                      "%s | Peers: %u | RTT: %u ms | Sync: %s",
                      roleStr, snap.peerCount, snap.rttMs, snap.syncEnabled ? "ON" : "OFF");
    }
    SetDlgItemTextA(hwnd, kIdStatusNetLbl, netBuf);

    char gameBuf[192] = {};
    if (snap.arenaMode && snap.coopMode) {
        std::snprintf(gameBuf, sizeof(gameBuf),
                      "Game: %s%s%s | Bases: %u/2 | Allies: %u | Pirates: %u | Shots: %llu",
                      PauseModeLabel(snap.pauseMode),
                      snap.lastPauseBy.empty() ? "" : " by ",
                      snap.lastPauseBy.empty() ? "" : snap.lastPauseBy.c_str(),
                      snap.basesAlive,
                      snap.p1Alive + snap.p2Alive,
                      snap.piratesAlive,
                      static_cast<unsigned long long>(snap.shotsSynced));
    } else if (snap.arenaMode) {
        std::snprintf(gameBuf, sizeof(gameBuf),
                      "Game: %s%s%s | P1: %u vs P2: %u | Orders: %llu | Shots: %llu",
                      PauseModeLabel(snap.pauseMode),
                      snap.lastPauseBy.empty() ? "" : " by ",
                      snap.lastPauseBy.empty() ? "" : snap.lastPauseBy.c_str(),
                      snap.p1Alive,
                      snap.p2Alive,
                      static_cast<unsigned long long>(snap.ordersForwarded),
                      static_cast<unsigned long long>(snap.shotsSynced));
    } else {
        std::snprintf(gameBuf, sizeof(gameBuf),
                      "Game: %s%s%s | Carcasses: %u | Synced: %u | Orders: %llu",
                      PauseModeLabel(snap.pauseMode),
                      snap.lastPauseBy.empty() ? "" : " by ",
                      snap.lastPauseBy.empty() ? "" : snap.lastPauseBy.c_str(),
                      snap.liveCarcasses,
                      snap.syncedShipCount,
                      static_cast<unsigned long long>(snap.ordersForwarded));
    }
    SetDlgItemTextA(hwnd, kIdStatusGameLbl, gameBuf);

    HWND syncBtn = GetDlgItem(hwnd, kIdBtnToggleSync);
    if (syncBtn) {
        SetWindowTextA(syncBtn, snap.syncEnabled ? "Stop Sync" : "Start Sync");
        EnableWindow(syncBtn, snap.isConnected ? TRUE : FALSE);
    }
    HWND arenaBtn = GetDlgItem(hwnd, kIdBtnSpawnArena);
    if (arenaBtn) {
        SetWindowTextA(arenaBtn, snap.arenaMode ? "Rematch" : "Start Match");
        EnableWindow(arenaBtn, snap.isConnected ? TRUE : FALSE);
    }

    static bool s_autoOpenedHangar = false;
    if (snap.isConnected && !s_autoOpenedHangar) {
        s_autoOpenedHangar = true;
        HangarWindow::ShowOrFocus();
    } else if (!snap.isConnected) {
        s_autoOpenedHangar = false;
    }

    if (!snap.matchBanner.empty()) {
        SetDlgItemTextA(hwnd, kIdMatchBanner, snap.matchBanner.c_str());
    } else if (snap.isConnected) {
        char hBuf[192] = {};
        std::snprintf(hBuf, sizeof(hBuf),
                      "Hangar: You [%s] | Partner [%s] | Budget: %u Cr",
                      snap.localReady ? "READY" : "NOT READY",
                      snap.remoteReady ? "READY" : "NOT READY",
                      snap.budgetCredits);
        SetDlgItemTextA(hwnd, kIdMatchBanner, hBuf);
    } else {
        SetDlgItemTextA(hwnd, kIdMatchBanner, "Connect Host & Client to configure Hangar & launch!");
    }

    if (snap.logRevision != g_lastLogRevision) {
        g_lastLogRevision = snap.logRevision;
        std::string combined;
        combined.reserve(snap.recentLogs.size() * 64);
        for (const auto& line : snap.recentLogs) {
            combined += line;
            combined += "\r\n";
        }
        HWND logHwnd = GetDlgItem(hwnd, kIdLogEdit);
        if (logHwnd) {
            SetWindowTextA(logHwnd, combined.c_str());
            const int len = GetWindowTextLengthA(logHwnd);
            SendMessageA(logHwnd, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
            SendMessageA(logHwnd, EM_SCROLLCARET, 0, 0);
        }
    }
}

HWND AddCtrl(HWND parent, const char* cls, const char* text, DWORD style,
             int x, int y, int w, int h, int id, DWORD exStyle = 0) {
    HWND ctrl = CreateWindowExA(
        exStyle, cls, text, WS_CHILD | WS_VISIBLE | style,
        x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleA(nullptr), nullptr);
    if (ctrl && g_font) {
        SendMessageA(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    }
    return ctrl;
}

LRESULT CALLBACK LobbyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_font = CreateFontA(
            -13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
        g_boldFont = CreateFontA(
            -14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");

        const SessionSnapshot initSnap = MpSession::GetSnapshot();
        char portBuf[16] = {};
        std::snprintf(portBuf, sizeof(portBuf), "%u", initSnap.port);

        // Row 1: Name / IP / Port
        AddCtrl(hwnd, "STATIC", "Name:", 0, 10, 13, 40, 18, 0);
        AddCtrl(hwnd, "EDIT", initSnap.playerName.c_str(), WS_BORDER | ES_AUTOHSCROLL, 52, 10, 95, 22, kIdNameEdit);

        AddCtrl(hwnd, "STATIC", "IP:", 0, 155, 13, 20, 18, 0);
        AddCtrl(hwnd, "EDIT", initSnap.targetIp.c_str(), WS_BORDER | ES_AUTOHSCROLL, 178, 10, 120, 22, kIdIpEdit);

        AddCtrl(hwnd, "STATIC", "Port:", 0, 306, 13, 34, 18, 0);
        AddCtrl(hwnd, "EDIT", portBuf, WS_BORDER | ES_NUMBER, 342, 10, 62, 22, kIdPortEdit);

        // Row 2: Host / Join / Disconnect / Sync / Hangar
        AddCtrl(hwnd, "BUTTON", "Host", BS_PUSHBUTTON, 10, 40, 74, 25, kIdBtnHost);
        AddCtrl(hwnd, "BUTTON", "Join IP", BS_PUSHBUTTON, 90, 40, 74, 25, kIdBtnJoin);
        AddCtrl(hwnd, "BUTTON", "Disconnect", BS_PUSHBUTTON, 170, 40, 86, 25, kIdBtnDisc);
        AddCtrl(hwnd, "BUTTON", "Start Sync", BS_PUSHBUTTON, 264, 40, 96, 25, kIdBtnToggleSync);
        HWND hangarBtn = AddCtrl(hwnd, "BUTTON", "Hangar & Shop", BS_PUSHBUTTON, 368, 40, 170, 25, kIdBtnOpenHangar);
        if (hangarBtn && g_boldFont) {
            SendMessageA(hangarBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);
        }

        // Row 3: Arena Preset selector + Spawn / Rematch button
        AddCtrl(hwnd, "STATIC", "Preset:", 0, 10, 74, 42, 18, 0);
        HWND presetCombo = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                                   56, 70, 272, 160, kIdPresetCombo);
        if (presetCombo) {
            for (uint8_t idx = 0; idx < static_cast<uint8_t>(ArenaPreset::Count); ++idx) {
                SendMessageA(presetCombo, CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(ArenaPresetLabel(static_cast<ArenaPreset>(idx))));
            }
            SendMessageA(presetCombo, CB_SETCURSEL, static_cast<WPARAM>(ArenaPreset::CoopCustomHangar), 0);
        }
        AddCtrl(hwnd, "BUTTON", "Start Match", BS_PUSHBUTTON, 336, 70, 202, 25, kIdBtnSpawnArena);

        // Row 4: Quick Pause / Speed Sync controls
        AddCtrl(hwnd, "STATIC", "Sync:", 0, 10, 106, 38, 18, 0);
        AddCtrl(hwnd, "BUTTON", "Pause", BS_PUSHBUTTON, 52, 102, 70, 24, kIdBtnPause);
        AddCtrl(hwnd, "BUTTON", "1x", BS_PUSHBUTTON, 128, 102, 50, 24, kIdBtnSpeed1);
        AddCtrl(hwnd, "BUTTON", "2x", BS_PUSHBUTTON, 184, 102, 50, 24, kIdBtnSpeed2);
        AddCtrl(hwnd, "BUTTON", "4x", BS_PUSHBUTTON, 240, 102, 50, 24, kIdBtnSpeed4);

        // Row 5: Two clean status lines
        AddCtrl(hwnd, "STATIC", "Idle | Peers: 0 | RTT: 0 ms | Sync: OFF", 0, 10, 132, 528, 18, kIdStatusNetLbl);
        AddCtrl(hwnd, "STATIC", "Game: ? | Carcasses: 0 | Synced: 0 | Orders: 0", 0, 10, 152, 528, 18, kIdStatusGameLbl);

        // Row 6: Prominent Match / Winner banner
        HWND bannerCtrl = AddCtrl(hwnd, "STATIC", "Connect Host & Client to start a 1v1 Skirmish",
                                  0, 10, 174, 528, 20, kIdMatchBanner);
        if (bannerCtrl && g_boldFont) {
            SendMessageA(bannerCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);
        }

        // Row 7: Event & Chat log
        AddCtrl(hwnd, "EDIT", "", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                10, 198, 528, 186, kIdLogEdit);

        // Row 8: Chat input + Send
        HWND chatEdit = AddCtrl(hwnd, "EDIT", "", WS_BORDER | ES_AUTOHSCROLL, 10, 392, 446, 24, kIdChatEdit);
        if (chatEdit) {
            g_origChatProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrA(chatEdit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&ChatEditSubclassProc)));
        }
        AddCtrl(hwnd, "BUTTON", "Send", BS_PUSHBUTTON, 464, 392, 74, 24, kIdBtnSend);

        SetTimer(hwnd, kTimerId, 100, nullptr);
        RefreshUi(hwnd);
        return 0;
    }

    case WM_TIMER:
        if (wParam == kTimerId) {
            RefreshUi(hwnd);
        }
        return 0;

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const std::string name = ReadDlgText(hwnd, kIdNameEdit);
        const std::string ip   = ReadDlgText(hwnd, kIdIpEdit);
        const std::string portStr = ReadDlgText(hwnd, kIdPortEdit);
        const uint16_t port = static_cast<uint16_t>(std::clamp(std::atoi(portStr.c_str()), 1024, 65535));

        switch (id) {
        case kIdBtnHost:       MpSession::RequestHost(name, port); break;
        case kIdBtnJoin:       MpSession::RequestConnect(name, ip, port); break;
        case kIdBtnDisc:       MpSession::RequestDisconnect(); break;
        case kIdBtnToggleSync: {
            const SessionSnapshot snap = MpSession::GetSnapshot();
            MpSession::RequestToggleSync(!snap.syncEnabled);
            break;
        }
        case kIdBtnOpenHangar:
            HangarWindow::ShowOrFocus();
            break;
        case kIdBtnSpawnArena: {
            HWND presetCombo = GetDlgItem(hwnd, kIdPresetCombo);
            LRESULT sel = presetCombo ? SendMessageA(presetCombo, CB_GETCURSEL, 0, 0) : 0;
            if (sel == CB_ERR || sel < 0 || sel >= static_cast<LRESULT>(ArenaPreset::Count)) {
                sel = 0;
            }
            const ArenaPreset preset = static_cast<ArenaPreset>(sel);
            if (IsCustomHangarPreset(preset)) {
                const SessionSnapshot snap = MpSession::GetSnapshot();
                if (snap.isHost && snap.isConnected && snap.localReady && snap.remoteReady) {
                    MpSession::RequestLaunchCustomMatch(preset);
                } else {
                    HangarWindow::ShowOrFocus();
                }
            } else {
                MpSession::RequestSpawnArena(preset);
            }
            break;
        }
        case kIdBtnPause:      MpSession::RequestSetPause(0); break;
        case kIdBtnSpeed1: MpSession::RequestSetPause(1); break;
        case kIdBtnSpeed2: MpSession::RequestSetPause(2); break;
        case kIdBtnSpeed4: MpSession::RequestSetPause(3); break;
        case kIdBtnSend:   SendChatFromInput(hwnd); break;
        default: break;
        }
        return 0;
    }

    case WM_CLOSE:
        if (g_stopping.load(std::memory_order_acquire)) {
            DestroyWindow(hwnd);
        } else {
            ShowWindow(hwnd, SW_MINIMIZE);
        }
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        HangarWindow::Destroy();
        if (g_font) {
            DeleteObject(g_font);
            g_font = nullptr;
        }
        if (g_boldFont) {
            DeleteObject(g_boldFont);
            g_boldFont = nullptr;
        }
        g_hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

DWORD WINAPI LobbyUiThreadProc(LPVOID) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = LobbyWndProc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = "StarWolvesMPLobbyWnd";
    RegisterClassA(&wc);

    const int winX = ReadEnvInt("SW_MP_WINX", 20);
    const int winY = ReadEnvInt("SW_MP_WINY", 20);
    const SessionSnapshot snap = MpSession::GetSnapshot();
    char title[128] = {};
    std::snprintf(title, sizeof(title), "StarWolvesMP Lobby [%s]", snap.playerName.c_str());

    RECT rc{ 0, 0, 548, 432 };
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
    AdjustWindowRect(&rc, style, FALSE);

    g_hwnd = CreateWindowExA(
        0,
        wc.lpszClassName,
        title,
        style,
        winX, winY,
        rc.right - rc.left,
        rc.bottom - rc.top,
        nullptr, nullptr, wc.hInstance, nullptr);

    MSG msg{};
    while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}

} // namespace

bool LobbyWindow::Start() {
    if (g_uiThread) return true;
    g_stopping.store(false, std::memory_order_release);
    g_uiThread = CreateThread(nullptr, 0, LobbyUiThreadProc, nullptr, 0, &g_uiThreadId);
    return g_uiThread != nullptr;
}

void LobbyWindow::Stop() {
    g_stopping.store(true, std::memory_order_release);
    if (g_hwnd) {
        PostMessageA(g_hwnd, WM_CLOSE, 0, 0);
    }
    if (g_uiThread) {
        WaitForSingleObject(g_uiThread, 2000);
        CloseHandle(g_uiThread);
        g_uiThread = nullptr;
        g_uiThreadId = 0;
    }
}

} // namespace swmp
