#include "HangarWindow.h"
#include "../game/HangarCatalog.h"
#include "../net/MpSession.h"
#include "../net/Protocol.h"

#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace swmp {

namespace {

constexpr int kClientW = 824;
constexpr int kClientH = 582;

constexpr UINT_PTR kTimerId = 101;

constexpr int kIdLblBudget       = 2001;
constexpr int kIdBudgetCombo     = 2002;
constexpr int kIdModeCombo       = 2003;
constexpr int kIdFleetList       = 2004;
constexpr int kIdBtnStarterFleet = 2005;
constexpr int kIdBtnClearPilots  = 2006;

constexpr int kIdLblSelectedHdr  = 2010;
constexpr int kIdChkActive       = 2011;
constexpr int kIdBtnAutoEquip    = 2012;
constexpr int kIdBtnStripShip    = 2013;
constexpr int kIdPilotCombo      = 2014;
constexpr int kIdHullCombo       = 2015;
constexpr int kIdLblHullStats    = 2016;

constexpr int kIdLblSecLeft      = 2020;
constexpr int kIdLblSecRight     = 2021;

constexpr int kIdBaseTurretLbl0  = 2100; // +0..3
constexpr int kIdBaseTurretCmb0  = 2110; // +0..3
constexpr int kIdBaseSysLbl0     = 2120; // +0..4
constexpr int kIdBaseSysCmb0     = 2130; // +0..4

constexpr int kIdBigGunLbl0      = 2200; // +0..2
constexpr int kIdBigGunCmb0      = 2210; // +0..2
constexpr int kIdSmallGunLbl0    = 2220; // +0..3
constexpr int kIdSmallGunCmb0    = 2230; // +0..3
constexpr int kIdRocketLbl0      = 2240; // +0..3
constexpr int kIdRocketCmb0      = 2250; // +0..3
constexpr int kIdFighterSysLbl0  = 2260; // +0..3
constexpr int kIdFighterSysCmb0  = 2270; // +0..3

constexpr int kIdLblPartnerStatus = 2300;
constexpr int kIdBtnReady         = 2301;
constexpr int kIdBtnStartMission  = 2302;
constexpr int kIdBtnClose         = 2303;

HWND  g_hwnd = nullptr;
HFONT g_font = nullptr;
HFONT g_boldFont = nullptr;

int  g_selectedSlot = 0; // 0 = Base Mothership, 1..6 = Pilot Slots
bool g_updatingUi = false;
PlayerFleetConfig g_editFleet{};
uint64_t g_lastHangarRev = 0;
bool g_lastPilotDropdownWasBase = false;

int ReadEnvInt(const char* name, int fallback) {
    char buf[64] = {};
    const DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) {
        return std::atoi(buf);
    }
    return fallback;
}

HWND AddCtrl(HWND parent, const char* cls, const char* text, DWORD style,
             int x, int y, int w, int h, int id) {
    HWND ctrl = CreateWindowExA(
        0, cls, text, WS_CHILD | WS_VISIBLE | style,
        x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleA(nullptr), nullptr);
    if (ctrl && g_font) {
        SendMessageA(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    }
    return ctrl;
}

void PopulateModuleCombo(HWND cmb, const ModuleSpec* mods, size_t count) {
    if (!cmb) return;
    SendMessageA(cmb, CB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < count; ++i) {
        char line[128] = {};
        if (i == 0) {
            std::snprintf(line, sizeof(line), "%s", mods[i].displayName);
        } else {
            std::snprintf(line, sizeof(line), "%s (%u Cr)", mods[i].displayName, mods[i].cost);
        }
        SendMessageA(cmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
    }
}

void PopulatePilotCombo(HWND cmb, bool forBase) {
    if (!cmb) return;
    SendMessageA(cmb, CB_RESETCONTENT, 0, 0);
    size_t cnt = 0;
    const PilotSpec* pilots = forBase ? GetBasePilotCatalog(cnt) : GetFighterPilotCatalog(cnt);
    for (size_t i = 0; i < cnt; ++i) {
        char line[160] = {};
        std::snprintf(line, sizeof(line), "%s - %s (%u Cr)",
                      pilots[i].displayName, pilots[i].role, pilots[i].cost);
        SendMessageA(cmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
    }
    g_lastPilotDropdownWasBase = forBase;
}

void PopulateHullCombo(HWND cmb, bool forBase) {
    if (!cmb) return;
    SendMessageA(cmb, CB_RESETCONTENT, 0, 0);
    if (forBase) {
        SendMessageA(cmb, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>("Mothership (HP:2000 SH:200 | 4 Turrets, 5 Systems) - FREE BASE"));
        SendMessageA(cmb, CB_SETCURSEL, 0, 0);
        return;
    }
    size_t cnt = 0;
    const HullSpec* hulls = GetHullCatalog(cnt);
    for (size_t i = 0; i < cnt; ++i) {
        char line[160] = {};
        std::snprintf(line, sizeof(line), "%s (%u Cr | HP:%u SH:%u | BG:%u SG:%u R:%u SYS:%u)",
                      hulls[i].displayName, hulls[i].cost, hulls[i].hp, hulls[i].shield,
                      hulls[i].bigGuns, hulls[i].smallGuns, hulls[i].rockets, hulls[i].systems);
        SendMessageA(cmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
    }
}

void RefreshRosterList(HWND hwnd) {
    HWND list = GetDlgItem(hwnd, kIdFleetList);
    if (!list) return;

    g_updatingUi = true;
    SendMessageA(list, LB_RESETCONTENT, 0, 0);

    {
        const PilotSpec& bp = GetBasePilotSpecSafe(g_editFleet.base.pilotIdx);
        char line[160] = {};
        std::snprintf(line, sizeof(line), "[BASE] Mothership | %s (%u Cr)",
                      bp.displayName, ComputeBaseCost(g_editFleet.base));
        SendMessageA(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
    }

    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        const PilotSlotLoadout& ps = g_editFleet.pilots[i];
        char line[160] = {};
        if (!ps.active) {
            std::snprintf(line, sizeof(line), "[P%zu] (Empty Pilot Slot)", i + 1);
        } else {
            const HullSpec& hull = GetHullSpecSafe(ps.hullIdx);
            const PilotSpec& pilot = GetFighterPilotSpecSafe(ps.pilotIdx);
            std::snprintf(line, sizeof(line), "[P%zu] %s | %s (%u Cr)",
                          i + 1, hull.displayName, pilot.displayName, ComputePilotSlotCost(ps));
        }
        SendMessageA(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line));
    }

    SendMessageA(list, LB_SETCURSEL, static_cast<WPARAM>(g_selectedSlot), 0);
    g_updatingUi = false;
}

void ShowGroupControls(HWND hwnd, int baseId, int count, int nCmdShow) {
    for (int i = 0; i < count; ++i) {
        HWND c = GetDlgItem(hwnd, baseId + i);
        if (c) ShowWindow(c, nCmdShow);
    }
}

void SyncSlotComboWithEmptyNa(HWND cmb, bool enabled, uint8_t value, size_t catalogCount) {
    if (!cmb) return;
    EnableWindow(cmb, enabled ? TRUE : FALSE);
    if (enabled) {
        const WPARAM sel = (value < catalogCount) ? static_cast<WPARAM>(value) : 0;
        SendMessageA(cmb, CB_SETCURSEL, sel, 0);
    } else {
        SendMessageA(cmb, CB_SETCURSEL, 0, 0);
    }
}

void RefreshSlotConfigurator(HWND hwnd) {
    g_updatingUi = true;
    const bool isBase = (g_selectedSlot == 0);

    HWND chkActive = GetDlgItem(hwnd, kIdChkActive);
    HWND pilotCmb  = GetDlgItem(hwnd, kIdPilotCombo);
    HWND hullCmb   = GetDlgItem(hwnd, kIdHullCombo);

    if (isBase) {
        SetDlgItemTextA(hwnd, kIdLblSecLeft, "MOTHERSHIP TURRETS (4 Slots)");
        SetDlgItemTextA(hwnd, kIdLblSecRight, "MOTHERSHIP SYSTEMS (5 Slots - BigShip)");
        ShowGroupControls(hwnd, kIdBaseTurretLbl0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdBaseTurretCmb0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdBaseSysLbl0, 5, SW_SHOW);
        ShowGroupControls(hwnd, kIdBaseSysCmb0, 5, SW_SHOW);

        ShowGroupControls(hwnd, kIdBigGunLbl0, 3, SW_HIDE);
        ShowGroupControls(hwnd, kIdBigGunCmb0, 3, SW_HIDE);
        ShowGroupControls(hwnd, kIdSmallGunLbl0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdSmallGunCmb0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdRocketLbl0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdRocketCmb0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdFighterSysLbl0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdFighterSysCmb0, 4, SW_HIDE);

        if (chkActive) {
            SendMessageA(chkActive, BM_SETCHECK, BST_CHECKED, 0);
            EnableWindow(chkActive, FALSE);
        }
        PopulatePilotCombo(pilotCmb, true);
        SendMessageA(pilotCmb, CB_SETCURSEL, g_editFleet.base.pilotIdx, 0);
        EnableWindow(pilotCmb, TRUE);

        PopulateHullCombo(hullCmb, true);
        EnableWindow(hullCmb, FALSE);

        char hdr[128] = {};
        std::snprintf(hdr, sizeof(hdr), "Configuring: [BASE] Mothership  |  Loadout Cost: %u Cr",
                      ComputeBaseCost(g_editFleet.base));
        SetDlgItemTextA(hwnd, kIdLblSelectedHdr, hdr);
        SetDlgItemTextA(hwnd, kIdLblHullStats,
                        "Base Hull: FREE  |  HP: 2000  |  Shield: 200  |  Slots: 4 Turrets, 5 BigShip Systems");

        size_t turCnt = 0, sysCnt = 0;
        GetTurretCatalog(turCnt);
        GetBaseSystemCatalog(sysCnt);
        for (size_t i = 0; i < kMaxBaseTurrets; ++i) {
            SyncSlotComboWithEmptyNa(GetDlgItem(hwnd, kIdBaseTurretCmb0 + static_cast<int>(i)),
                                     true, g_editFleet.base.turrets[i], turCnt);
        }
        for (size_t i = 0; i < kMaxBaseSystems; ++i) {
            SyncSlotComboWithEmptyNa(GetDlgItem(hwnd, kIdBaseSysCmb0 + static_cast<int>(i)),
                                     true, g_editFleet.base.systems[i], sysCnt);
        }
    } else {
        const size_t pIdx = static_cast<size_t>(g_selectedSlot - 1);
        const PilotSlotLoadout& ps = g_editFleet.pilots[pIdx];
        const HullSpec& hull = GetHullSpecSafe(ps.hullIdx);
        const bool active = (ps.active != 0);

        SetDlgItemTextA(hwnd, kIdLblSecLeft, "FIGHTER WEAPONS (Big & Small Guns)");
        SetDlgItemTextA(hwnd, kIdLblSecRight, "MISSILES & FIGHTER SYSTEMS");
        ShowGroupControls(hwnd, kIdBaseTurretLbl0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdBaseTurretCmb0, 4, SW_HIDE);
        ShowGroupControls(hwnd, kIdBaseSysLbl0, 5, SW_HIDE);
        ShowGroupControls(hwnd, kIdBaseSysCmb0, 5, SW_HIDE);

        ShowGroupControls(hwnd, kIdBigGunLbl0, 3, SW_SHOW);
        ShowGroupControls(hwnd, kIdBigGunCmb0, 3, SW_SHOW);
        ShowGroupControls(hwnd, kIdSmallGunLbl0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdSmallGunCmb0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdRocketLbl0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdRocketCmb0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdFighterSysLbl0, 4, SW_SHOW);
        ShowGroupControls(hwnd, kIdFighterSysCmb0, 4, SW_SHOW);

        if (chkActive) {
            EnableWindow(chkActive, TRUE);
            SendMessageA(chkActive, BM_SETCHECK, active ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        if (g_lastPilotDropdownWasBase) {
            PopulatePilotCombo(pilotCmb, false);
        }
        if (SendMessageA(pilotCmb, CB_GETCOUNT, 0, 0) == 0) {
            PopulatePilotCombo(pilotCmb, false);
        }
        SendMessageA(pilotCmb, CB_SETCURSEL, ps.pilotIdx, 0);
        EnableWindow(pilotCmb, active ? TRUE : FALSE);

        size_t hullCnt = 0;
        GetHullCatalog(hullCnt);
        if (SendMessageA(hullCmb, CB_GETCOUNT, 0, 0) != static_cast<LRESULT>(hullCnt)) {
            PopulateHullCombo(hullCmb, false);
        }
        SendMessageA(hullCmb, CB_SETCURSEL, ps.hullIdx, 0);
        EnableWindow(hullCmb, active ? TRUE : FALSE);

        char hdr[160] = {};
        if (active) {
            std::snprintf(hdr, sizeof(hdr), "Configuring: Pilot #%zu [%s]  |  Ship Total: %u Cr",
                          pIdx + 1, hull.displayName, ComputePilotSlotCost(ps));
        } else {
            std::snprintf(hdr, sizeof(hdr), "Configuring: Pilot #%zu [EMPTY SLOT - Check box above to deploy]", pIdx + 1);
        }
        SetDlgItemTextA(hwnd, kIdLblSelectedHdr, hdr);

        char stats[160] = {};
        std::snprintf(stats, sizeof(stats),
                      "Hull Cost: %u Cr  |  HP: %u  |  Shield: %u  |  Slots: %u BG, %u SG, %u Rkt, %u Sys",
                      hull.cost, hull.hp, hull.shield,
                      hull.bigGuns, hull.smallGuns, hull.rockets, hull.systems);
        SetDlgItemTextA(hwnd, kIdLblHullStats, stats);

        size_t bgCnt = 0, sgCnt = 0, rkCnt = 0, fsCnt = 0;
        GetBigGunCatalog(bgCnt);
        GetSmallGunCatalog(sgCnt);
        GetRocketCatalog(rkCnt);
        GetFighterSystemCatalog(fsCnt);

        for (size_t i = 0; i < 3; ++i) {
            SyncSlotComboWithEmptyNa(GetDlgItem(hwnd, kIdBigGunCmb0 + static_cast<int>(i)),
                                     active && (i < hull.bigGuns), ps.bigGuns[i], bgCnt);
        }
        for (size_t i = 0; i < 4; ++i) {
            SyncSlotComboWithEmptyNa(GetDlgItem(hwnd, kIdSmallGunCmb0 + static_cast<int>(i)),
                                     active && (i < hull.smallGuns), ps.smallGuns[i], sgCnt);
            SyncSlotComboWithEmptyNa(GetDlgItem(hwnd, kIdRocketCmb0 + static_cast<int>(i)),
                                     active && (i < hull.rockets), ps.rockets[i], rkCnt);
            SyncSlotComboWithEmptyNa(GetDlgItem(hwnd, kIdFighterSysCmb0 + static_cast<int>(i)),
                                     active && (i < hull.systems), ps.systems[i], fsCnt);
        }
    }

    g_updatingUi = false;
}

void RefreshStatusAndControls(HWND hwnd) {
    const SessionSnapshot snap = MpSession::GetSnapshot();

    if (snap.hangarRevision != g_lastHangarRev) {
        g_lastHangarRev = snap.hangarRevision;
        const PlayerFleetConfig latest = MpSession::GetLocalFleetConfig();
        if (std::memcmp(&g_editFleet, &latest, sizeof(PlayerFleetConfig)) != 0) {
            g_editFleet = latest;
            RefreshRosterList(hwnd);
            RefreshSlotConfigurator(hwnd);
        }
    }

    const uint32_t localSpent = ComputeFleetCost(g_editFleet);
    const bool overBudget = (localSpent > snap.budgetCredits);
    char budgetBuf[192] = {};
    if (overBudget) {
        std::snprintf(budgetBuf, sizeof(budgetBuf),
                      "Budget: %u Cr  |  Spent: %u Cr  |  OVER BUDGET by %u Cr!",
                      snap.budgetCredits, localSpent, localSpent - snap.budgetCredits);
    } else {
        std::snprintf(budgetBuf, sizeof(budgetBuf),
                      "Budget: %u Cr  |  Spent: %u Cr  |  Remaining: %u Cr",
                      snap.budgetCredits, localSpent, snap.budgetCredits - localSpent);
    }
    SetDlgItemTextA(hwnd, kIdLblBudget, budgetBuf);

    // Sync Host Budget & Mode combos without triggering change events
    g_updatingUi = true;
    HWND budCmb = GetDlgItem(hwnd, kIdBudgetCombo);
    if (budCmb) {
        EnableWindow(budCmb, (snap.isHost && snap.isConnected) ? TRUE : FALSE);
        int bestIdx = 1;
        for (int i = 0; i < static_cast<int>(kBudgetPresetCount); ++i) {
            if (kBudgetPresets[i] == snap.budgetCredits) {
                bestIdx = i;
                break;
            }
        }
        if (SendMessageA(budCmb, CB_GETDROPPEDSTATE, 0, 0) == 0) {
            SendMessageA(budCmb, CB_SETCURSEL, bestIdx, 0);
        }
    }
    HWND modeCmb = GetDlgItem(hwnd, kIdModeCombo);
    if (modeCmb) {
        EnableWindow(modeCmb, (snap.isHost && snap.isConnected) ? TRUE : FALSE);
        const int modeIdx = (snap.customMode == ArenaPreset::DuelCustomHangar) ? 1 : 0;
        if (SendMessageA(modeCmb, CB_GETDROPPEDSTATE, 0, 0) == 0) {
            SendMessageA(modeCmb, CB_SETCURSEL, modeIdx, 0);
        }
    }
    g_updatingUi = false;

    // Partner status banner
    char partnerBuf[256] = {};
    if (!snap.isConnected) {
        std::snprintf(partnerBuf, sizeof(partnerBuf),
                      "Partner: Not connected (Connect Host & Client in Lobby to sync fleets & Ready check)");
    } else if (!snap.hasRemoteFleet) {
        std::snprintf(partnerBuf, sizeof(partnerBuf),
                      "Partner (%s): Connected - waiting for Hangar fleet sync...",
                      snap.remotePlayerName.empty() ? "Peer" : snap.remotePlayerName.c_str());
    } else {
        std::snprintf(partnerBuf, sizeof(partnerBuf),
                      "Partner (%s): %s  |  Base + %u/6 Pilots  |  %u / %u Cr",
                      snap.remotePlayerName.empty() ? "Peer" : snap.remotePlayerName.c_str(),
                      snap.remoteReady ? "READY!" : "NOT READY (Configuring...)",
                      static_cast<unsigned>(snap.remoteActivePilots),
                      snap.remoteSpent,
                      snap.budgetCredits);
    }
    SetDlgItemTextA(hwnd, kIdLblPartnerStatus, partnerBuf);

    // Ready button
    HWND btnReady = GetDlgItem(hwnd, kIdBtnReady);
    if (btnReady) {
        if (!snap.isConnected) {
            SetWindowTextA(btnReady, "Connect to Ready");
            EnableWindow(btnReady, FALSE);
        } else if (overBudget) {
            SetWindowTextA(btnReady, "OVER BUDGET!");
            EnableWindow(btnReady, FALSE);
        } else if (snap.localReady) {
            SetWindowTextA(btnReady, "READY (Click to Edit)");
            EnableWindow(btnReady, TRUE);
        } else {
            SetWindowTextA(btnReady, "MARK READY");
            EnableWindow(btnReady, TRUE);
        }
    }

    // Start Mission button (strictly gated on BOTH Ready + budget valid)
    HWND btnStart = GetDlgItem(hwnd, kIdBtnStartMission);
    if (btnStart) {
        const bool remoteValid = snap.hasRemoteFleet && (snap.remoteSpent <= snap.budgetCredits);
        const bool bothReady = snap.isConnected && snap.localReady && snap.remoteReady && !overBudget && remoteValid;
        if (!snap.isConnected) {
            SetWindowTextA(btnStart, "START MISSION (Need Partner)");
            EnableWindow(btnStart, FALSE);
        } else if (!bothReady) {
            SetWindowTextA(btnStart, "START MISSION (Need Both READY)");
            EnableWindow(btnStart, FALSE);
        } else if (snap.isHost) {
            SetWindowTextA(btnStart, (snap.customMode == ArenaPreset::DuelCustomHangar)
                ? "START 1v1 CUSTOM BATTLE!"
                : "START CO-OP PIRATE WAVES!");
            EnableWindow(btnStart, TRUE);
        } else {
            SetWindowTextA(btnStart, "BOTH READY - Host Clicks Start");
            EnableWindow(btnStart, FALSE);
        }
    }
}

void CommitLocalEdit(HWND hwnd, bool refreshConfigurator) {
    SanitizeFleetConfig(g_editFleet);
    MpSession::UpdateLocalFleetConfig(g_editFleet);
    RefreshRosterList(hwnd);
    if (refreshConfigurator) {
        RefreshSlotConfigurator(hwnd);
    } else {
        // Update header cost label cleanly without resetting combos
        if (g_selectedSlot == 0) {
            char hdr[128] = {};
            std::snprintf(hdr, sizeof(hdr), "Configuring: [BASE] Mothership  |  Loadout Cost: %u Cr",
                          ComputeBaseCost(g_editFleet.base));
            SetDlgItemTextA(hwnd, kIdLblSelectedHdr, hdr);
        } else {
            const size_t pIdx = static_cast<size_t>(g_selectedSlot - 1);
            const PilotSlotLoadout& ps = g_editFleet.pilots[pIdx];
            const HullSpec& hull = GetHullSpecSafe(ps.hullIdx);
            char hdr[160] = {};
            if (ps.active) {
                std::snprintf(hdr, sizeof(hdr), "Configuring: Pilot #%zu [%s]  |  Ship Total: %u Cr",
                              pIdx + 1, hull.displayName, ComputePilotSlotCost(ps));
            } else {
                std::snprintf(hdr, sizeof(hdr), "Configuring: Pilot #%zu [EMPTY SLOT - Check box above to deploy]", pIdx + 1);
            }
            SetDlgItemTextA(hwnd, kIdLblSelectedHdr, hdr);
        }
    }
    RefreshStatusAndControls(hwnd);
}

LRESULT CALLBACK HangarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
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

        g_editFleet = MpSession::GetLocalFleetConfig();
        SanitizeFleetConfig(g_editFleet);
        g_selectedSlot = 0;

        // Top Bar: Budget + Host Budget preset + Custom Mode
        HWND lblBudget = AddCtrl(hwnd, "STATIC", "Budget: 200,000 Cr", 0, 12, 14, 420, 20, kIdLblBudget);
        if (lblBudget && g_boldFont) SendMessageA(lblBudget, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);

        AddCtrl(hwnd, "STATIC", "Budget:", 0, 444, 14, 52, 18, 0);
        HWND budCmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 498, 10, 114, 150, kIdBudgetCombo);
        if (budCmb) {
            for (size_t i = 0; i < kBudgetPresetCount; ++i) {
                char txt[32] = {};
                const uint32_t b = kBudgetPresets[i];
                if (b >= 1000000u) {
                    std::snprintf(txt, sizeof(txt), "%u,%03u,%03u Cr", b / 1000000u, (b / 1000u) % 1000u, b % 1000u);
                } else {
                    std::snprintf(txt, sizeof(txt), "%u,%03u Cr", b / 1000u, b % 1000u);
                }
                SendMessageA(budCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(txt));
            }
            SendMessageA(budCmb, CB_SETCURSEL, 1, 0);
        }

        HWND modeCmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 618, 10, 194, 120, kIdModeCombo);
        if (modeCmb) {
            SendMessageA(modeCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>("CO-OP: Pirate Waves"));
            SendMessageA(modeCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>("1v1 Custom Arena"));
            SendMessageA(modeCmb, CB_SETCURSEL, 0, 0);
        }

        // Left Column: Roster List (Base + 6 Pilots)
        AddCtrl(hwnd, "STATIC", "FLEET ROSTER (Base + 6 Pilots):", 0, 12, 42, 264, 18, 0);
        AddCtrl(hwnd, "LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
                12, 62, 264, 384, kIdFleetList);
        AddCtrl(hwnd, "BUTTON", "Starter Squad", BS_PUSHBUTTON, 12, 452, 129, 26, kIdBtnStarterFleet);
        AddCtrl(hwnd, "BUTTON", "Clear Pilots", BS_PUSHBUTTON, 147, 452, 129, 26, kIdBtnClearPilots);

        // Right Column: Selected Slot Configurator & Shop
        HWND lblHdr = AddCtrl(hwnd, "STATIC", "Configuring: [BASE] Mothership", 0, 290, 42, 522, 20, kIdLblSelectedHdr);
        if (lblHdr && g_boldFont) SendMessageA(lblHdr, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);

        AddCtrl(hwnd, "BUTTON", "Deploy Pilot in Mission", BS_AUTOCHECKBOX | WS_TABSTOP, 290, 68, 220, 22, kIdChkActive);
        AddCtrl(hwnd, "BUTTON", "Auto-Equip Ship", BS_PUSHBUTTON, 578, 66, 114, 24, kIdBtnAutoEquip);
        AddCtrl(hwnd, "BUTTON", "Strip Modules", BS_PUSHBUTTON, 698, 66, 114, 24, kIdBtnStripShip);

        AddCtrl(hwnd, "STATIC", "Pilot:", 0, 290, 102, 50, 18, 0);
        AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 344, 98, 468, 220, kIdPilotCombo);

        AddCtrl(hwnd, "STATIC", "Hull:", 0, 290, 132, 50, 18, 0);
        AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 344, 128, 468, 240, kIdHullCombo);

        AddCtrl(hwnd, "STATIC", "", 0, 290, 158, 522, 18, kIdLblHullStats);

        AddCtrl(hwnd, "STATIC", "MOTHERSHIP TURRETS", 0, 290, 184, 254, 18, kIdLblSecLeft);
        AddCtrl(hwnd, "STATIC", "MOTHERSHIP SYSTEMS", 0, 558, 184, 254, 18, kIdLblSecRight);

        size_t turCnt = 0, bsCnt = 0, bgCnt = 0, sgCnt = 0, rkCnt = 0, fsCnt = 0;
        const ModuleSpec* turMods = GetTurretCatalog(turCnt);
        const ModuleSpec* bsMods  = GetBaseSystemCatalog(bsCnt);
        const ModuleSpec* bgMods  = GetBigGunCatalog(bgCnt);
        const ModuleSpec* sgMods  = GetSmallGunCatalog(sgCnt);
        const ModuleSpec* rkMods  = GetRocketCatalog(rkCnt);
        const ModuleSpec* fsMods  = GetFighterSystemCatalog(fsCnt);

        // Base Turret 1..4 (left) + Base System 1..5 (right)
        for (int i = 0; i < 4; ++i) {
            char lbl[24] = {};
            std::snprintf(lbl, sizeof(lbl), "Turret %d:", i + 1);
            const int y = 208 + i * 36;
            AddCtrl(hwnd, "STATIC", lbl, 0, 290, y + 4, 66, 18, kIdBaseTurretLbl0 + i);
            HWND cmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                               358, y, 186, 220, kIdBaseTurretCmb0 + i);
            PopulateModuleCombo(cmb, turMods, turCnt);
        }
        for (int i = 0; i < 5; ++i) {
            char lbl[24] = {};
            std::snprintf(lbl, sizeof(lbl), "System %d:", i + 1);
            const int y = 208 + i * 36;
            AddCtrl(hwnd, "STATIC", lbl, 0, 558, y + 4, 68, 18, kIdBaseSysLbl0 + i);
            HWND cmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                               628, y, 184, 220, kIdBaseSysCmb0 + i);
            PopulateModuleCombo(cmb, bsMods, bsCnt);
        }

        // Fighter Weapons (left: 3 BigGuns + 4 SmallGuns) & Missiles/Systems (right: 4 Rockets + 4 Systems)
        for (int i = 0; i < 3; ++i) {
            char lbl[24] = {};
            std::snprintf(lbl, sizeof(lbl), "Big Gun %d:", i + 1);
            const int y = 208 + i * 34;
            AddCtrl(hwnd, "STATIC", lbl, 0, 290, y + 4, 72, 18, kIdBigGunLbl0 + i);
            HWND cmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                               364, y, 180, 220, kIdBigGunCmb0 + i);
            PopulateModuleCombo(cmb, bgMods, bgCnt);
        }
        for (int i = 0; i < 4; ++i) {
            char lbl[24] = {};
            std::snprintf(lbl, sizeof(lbl), "SmallGun %d:", i + 1);
            const int y = 314 + i * 34;
            AddCtrl(hwnd, "STATIC", lbl, 0, 290, y + 4, 72, 18, kIdSmallGunLbl0 + i);
            HWND cmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                               364, y, 180, 220, kIdSmallGunCmb0 + i);
            PopulateModuleCombo(cmb, sgMods, sgCnt);
        }
        for (int i = 0; i < 4; ++i) {
            char lbl[24] = {};
            std::snprintf(lbl, sizeof(lbl), "Rocket %d:", i + 1);
            const int y = 208 + i * 34;
            AddCtrl(hwnd, "STATIC", lbl, 0, 558, y + 4, 68, 18, kIdRocketLbl0 + i);
            HWND cmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                               628, y, 184, 220, kIdRocketCmb0 + i);
            PopulateModuleCombo(cmb, rkMods, rkCnt);
        }
        for (int i = 0; i < 4; ++i) {
            char lbl[24] = {};
            std::snprintf(lbl, sizeof(lbl), "System %d:", i + 1);
            const int y = 348 + i * 34;
            AddCtrl(hwnd, "STATIC", lbl, 0, 558, y + 4, 68, 18, kIdFighterSysLbl0 + i);
            HWND cmb = AddCtrl(hwnd, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                               628, y, 184, 220, kIdFighterSysCmb0 + i);
            PopulateModuleCombo(cmb, fsMods, fsCnt);
        }

        // Bottom Bar: Partner Status + READY + START MISSION + Close
        HWND lblPartner = AddCtrl(hwnd, "STATIC", "Partner: Not connected", 0, 12, 494, 800, 22, kIdLblPartnerStatus);
        if (lblPartner && g_boldFont) SendMessageA(lblPartner, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);

        HWND btnReady = AddCtrl(hwnd, "BUTTON", "MARK READY", BS_PUSHBUTTON, 12, 524, 264, 44, kIdBtnReady);
        if (btnReady && g_boldFont) SendMessageA(btnReady, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);

        HWND btnStart = AddCtrl(hwnd, "BUTTON", "START MISSION", BS_PUSHBUTTON, 290, 524, 386, 44, kIdBtnStartMission);
        if (btnStart && g_boldFont) SendMessageA(btnStart, WM_SETFONT, reinterpret_cast<WPARAM>(g_boldFont), TRUE);

        AddCtrl(hwnd, "BUTTON", "Close Hangar", BS_PUSHBUTTON, 686, 524, 126, 44, kIdBtnClose);

        RefreshRosterList(hwnd);
        RefreshSlotConfigurator(hwnd);
        RefreshStatusAndControls(hwnd);
        SetTimer(hwnd, kTimerId, 150, nullptr);
        return 0;
    }

    case WM_TIMER:
        if (wParam == kTimerId) {
            RefreshStatusAndControls(hwnd);
        }
        return 0;

    case WM_COMMAND: {
        if (g_updatingUi) return 0;

        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == kIdFleetList && code == LBN_SELCHANGE) {
            LRESULT sel = SendMessageA(GetDlgItem(hwnd, kIdFleetList), LB_GETCURSEL, 0, 0);
            if (sel != LB_ERR && sel >= 0 && sel <= static_cast<LRESULT>(kMaxPilotSlots)) {
                g_selectedSlot = static_cast<int>(sel);
                RefreshSlotConfigurator(hwnd);
            }
            return 0;
        }

        if (id == kIdBudgetCombo && code == CBN_SELCHANGE) {
            LRESULT sel = SendMessageA(GetDlgItem(hwnd, kIdBudgetCombo), CB_GETCURSEL, 0, 0);
            LRESULT modeSel = SendMessageA(GetDlgItem(hwnd, kIdModeCombo), CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < static_cast<LRESULT>(kBudgetPresetCount)) {
                const ArenaPreset mode = (modeSel == 1) ? ArenaPreset::DuelCustomHangar : ArenaPreset::CoopCustomHangar;
                MpSession::RequestSetBudget(kBudgetPresets[sel], mode);
                RefreshStatusAndControls(hwnd);
            }
            return 0;
        }

        if (id == kIdModeCombo && code == CBN_SELCHANGE) {
            const SessionSnapshot snap = MpSession::GetSnapshot();
            LRESULT modeSel = SendMessageA(GetDlgItem(hwnd, kIdModeCombo), CB_GETCURSEL, 0, 0);
            const ArenaPreset mode = (modeSel == 1) ? ArenaPreset::DuelCustomHangar : ArenaPreset::CoopCustomHangar;
            MpSession::RequestSetBudget(snap.budgetCredits, mode);
            RefreshStatusAndControls(hwnd);
            return 0;
        }

        if (id == kIdBtnStarterFleet) {
            const SessionSnapshot snap = MpSession::GetSnapshot();
            g_editFleet = MakeStarterFleet(snap.budgetCredits);
            CommitLocalEdit(hwnd, true);
            return 0;
        }

        if (id == kIdBtnClearPilots) {
            for (size_t i = 0; i < kMaxPilotSlots; ++i) {
                g_editFleet.pilots[i].active = 0u;
                StripPilotModules(g_editFleet.pilots[i]);
            }
            CommitLocalEdit(hwnd, true);
            return 0;
        }

        if (id == kIdChkActive && g_selectedSlot > 0) {
            const size_t pIdx = static_cast<size_t>(g_selectedSlot - 1);
            const LRESULT checked = SendMessageA(GetDlgItem(hwnd, kIdChkActive), BM_GETCHECK, 0, 0);
            g_editFleet.pilots[pIdx].active = (checked == BST_CHECKED) ? 1u : 0u;
            CommitLocalEdit(hwnd, true);
            return 0;
        }

        if (id == kIdBtnAutoEquip) {
            const SessionSnapshot snap = MpSession::GetSnapshot();
            if (g_selectedSlot == 0) {
                AutoEquipBaseLoadout(g_editFleet.base, ComputeAutoEquipBudgetForBase(g_editFleet, snap.budgetCredits));
            } else {
                const size_t pIdx = static_cast<size_t>(g_selectedSlot - 1);
                g_editFleet.pilots[pIdx].active = 1u;
                AutoEquipPilotSlot(g_editFleet.pilots[pIdx],
                                   ComputeAutoEquipBudgetForPilot(g_editFleet, pIdx, snap.budgetCredits));
            }
            CommitLocalEdit(hwnd, true);
            return 0;
        }

        if (id == kIdBtnStripShip) {
            if (g_selectedSlot == 0) {
                StripBaseModules(g_editFleet.base);
            } else {
                StripPilotModules(g_editFleet.pilots[g_selectedSlot - 1]);
            }
            CommitLocalEdit(hwnd, true);
            return 0;
        }

        if (id == kIdPilotCombo && code == CBN_SELCHANGE) {
            LRESULT sel = SendMessageA(GetDlgItem(hwnd, kIdPilotCombo), CB_GETCURSEL, 0, 0);
            if (sel != LB_ERR && sel >= 0) {
                if (g_selectedSlot == 0) {
                    g_editFleet.base.pilotIdx = static_cast<uint8_t>(sel);
                } else {
                    g_editFleet.pilots[g_selectedSlot - 1].pilotIdx = static_cast<uint8_t>(sel);
                }
                CommitLocalEdit(hwnd, false);
            }
            return 0;
        }

        if (id == kIdHullCombo && code == CBN_SELCHANGE && g_selectedSlot > 0) {
            LRESULT sel = SendMessageA(GetDlgItem(hwnd, kIdHullCombo), CB_GETCURSEL, 0, 0);
            if (sel != LB_ERR && sel >= 0) {
                g_editFleet.pilots[g_selectedSlot - 1].hullIdx = static_cast<uint8_t>(sel);
                CommitLocalEdit(hwnd, true);
            }
            return 0;
        }

        if (code == CBN_SELCHANGE) {
            auto readCmb = [&](int ctrlId) -> uint8_t {
                LRESULT s = SendMessageA(GetDlgItem(hwnd, ctrlId), CB_GETCURSEL, 0, 0);
                return (s != CB_ERR && s >= 0) ? static_cast<uint8_t>(s) : 0u;
            };
            if (id >= kIdBaseTurretCmb0 && id < kIdBaseTurretCmb0 + 4 && g_selectedSlot == 0) {
                g_editFleet.base.turrets[id - kIdBaseTurretCmb0] = readCmb(id);
                CommitLocalEdit(hwnd, false);
                return 0;
            }
            if (id >= kIdBaseSysCmb0 && id < kIdBaseSysCmb0 + 5 && g_selectedSlot == 0) {
                g_editFleet.base.systems[id - kIdBaseSysCmb0] = readCmb(id);
                CommitLocalEdit(hwnd, false);
                return 0;
            }
            if (g_selectedSlot > 0) {
                PilotSlotLoadout& ps = g_editFleet.pilots[g_selectedSlot - 1];
                if (id >= kIdBigGunCmb0 && id < kIdBigGunCmb0 + 3) {
                    ps.bigGuns[id - kIdBigGunCmb0] = readCmb(id);
                    CommitLocalEdit(hwnd, false);
                    return 0;
                }
                if (id >= kIdSmallGunCmb0 && id < kIdSmallGunCmb0 + 4) {
                    ps.smallGuns[id - kIdSmallGunCmb0] = readCmb(id);
                    CommitLocalEdit(hwnd, false);
                    return 0;
                }
                if (id >= kIdRocketCmb0 && id < kIdRocketCmb0 + 4) {
                    ps.rockets[id - kIdRocketCmb0] = readCmb(id);
                    CommitLocalEdit(hwnd, false);
                    return 0;
                }
                if (id >= kIdFighterSysCmb0 && id < kIdFighterSysCmb0 + 4) {
                    ps.systems[id - kIdFighterSysCmb0] = readCmb(id);
                    CommitLocalEdit(hwnd, false);
                    return 0;
                }
            }
        }

        if (id == kIdBtnReady) {
            const SessionSnapshot snap = MpSession::GetSnapshot();
            MpSession::RequestSetReady(!snap.localReady);
            RefreshStatusAndControls(hwnd);
            return 0;
        }

        if (id == kIdBtnStartMission) {
            const SessionSnapshot snap = MpSession::GetSnapshot();
            MpSession::RequestLaunchCustomMatch(snap.customMode);
            RefreshStatusAndControls(hwnd);
            return 0;
        }

        if (id == kIdBtnClose) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        return 0;
    }

    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        if (g_font) {
            DeleteObject(g_font);
            g_font = nullptr;
        }
        if (g_boldFont) {
            DeleteObject(g_boldFont);
            g_boldFont = nullptr;
        }
        g_hwnd = nullptr;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void EnsureWindowCreated() {
    if (g_hwnd && IsWindow(g_hwnd)) return;

    WNDCLASSA wc{};
    wc.lpfnWndProc = HangarWndProc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = "StarWolvesMPHangarWnd";
    RegisterClassA(&wc);

    RECT rc{ 0, 0, kClientW, kClientH };
    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&rc, kStyle, FALSE);

    const int winX = ReadEnvInt("SW_MP_WINX", 40) + 30;
    const int winY = ReadEnvInt("SW_MP_WINY", 40) + 50;
    const SessionSnapshot snap = MpSession::GetSnapshot();
    char title[128] = {};
    std::snprintf(title, sizeof(title), "StarWolvesMP Hangar & Shop [%s]", snap.playerName.c_str());

    g_hwnd = CreateWindowExA(
        0,
        "StarWolvesMPHangarWnd",
        title,
        kStyle,
        winX, winY,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
}

} // namespace

void HangarWindow::ShowOrFocus() {
    EnsureWindowCreated();
    if (!g_hwnd) return;
    ShowWindow(g_hwnd, SW_RESTORE);
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
    RefreshStatusAndControls(g_hwnd);
}

void HangarWindow::Hide() {
    if (g_hwnd && IsWindow(g_hwnd)) {
        ShowWindow(g_hwnd, SW_HIDE);
    }
}

void HangarWindow::Destroy() {
    if (g_hwnd && IsWindow(g_hwnd)) {
        DestroyWindow(g_hwnd);
    }
}

bool HangarWindow::IsVisible() {
    return g_hwnd && IsWindow(g_hwnd) && IsWindowVisible(g_hwnd);
}

} // namespace swmp
