#include "MpHooksInternal.h"
#include "FleetTransfer.h"
#include "../core/Logger.h"
#include "../core/TextEncoding.h"
#include "../game/HangarCatalog.h"
#include "../net/MpSession.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace swmp::hooks_detail {

bool WriteTextFileAtomic(const std::string& path, const char* content) {
    char tmpPath[MAX_PATH] = {};
    std::snprintf(tmpPath, sizeof(tmpPath), "%s.tmp.%lu", path.c_str(), static_cast<unsigned long>(GetCurrentProcessId()));
    FILE* f = nullptr;
    if (fopen_s(&f, tmpPath, "wb") != 0 || !f) {
        return false;
    }
    const size_t len = std::strlen(content);
    const size_t written = std::fwrite(content, 1, len, f);
    std::fclose(f);
    if (written != len) {
        DeleteFileA(tmpPath);
        return false;
    }
    if (!MoveFileExA(tmpPath, path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(tmpPath);
        return false;
    }
    return true;
}

bool EnsureEmptyArenaLevelFiles() {
    char exePath[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0) {
        return false;
    }
    std::string exeDir(exePath);
    const size_t slash = exeDir.find_last_of("\\/");
    if (slash == std::string::npos) {
        return false;
    }
    exeDir.resize(slash);

    const std::string dirData     = exeDir + "\\DATA";
    const std::string dirScripts  = dirData + "\\Scripts";
    const std::string dirArena    = dirScripts + "\\mp_arena";
    const std::string dirGui      = dirData + "\\GUI";
    const std::string dirSplash   = dirGui + "\\Splash";
    const std::string dirPreCache = dirData + "\\PreCache";
    CreateDirectoryA(dirData.c_str(), nullptr);
    CreateDirectoryA(dirScripts.c_str(), nullptr);
    CreateDirectoryA(dirArena.c_str(), nullptr);
    CreateDirectoryA(dirGui.c_str(), nullptr);
    CreateDirectoryA(dirSplash.c_str(), nullptr);
    CreateDirectoryA(dirPreCache.c_str(), nullptr);

    static constexpr const char* kSplashSpl =
        "[SystemInformation]\r\n"
        "systems_count = 0\r\n";
    static constexpr const char* kPreCacheTxt =
        "PRIORITY    FORMAT WIDTH HEIGHT MIPCNT MAXRFC ZERORFC LIFETIME SIZE Kb NAME\r\n";
    WriteTextFileAtomic(dirSplash + "\\mp_arena.spl", kSplashSpl);
    WriteTextFileAtomic(dirPreCache + "\\mp_arena.txtcache", kPreCacheTxt);

    static constexpr const char* kLevelLst =
        "sys_IncludeFileList =\r\n"
        "{\r\n"
        "\t\"arena.script\"\r\n"
        "}\r\n";

    static constexpr const char* kArenaScriptUtf8 =
        "-- StarWolvesMP Frontier Sector Arena: Sektor Korynt (auto-generated)\r\n"
        "InitMap(2400, 2400, 10, 100);\r\n"
        "InitEnvironment(\"GreenBlue.env\");\r\n\r\n"
        "-- Mgławice i obłoki kosmicznego pyłu\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(520, 45, 380), Vector3(0.0, -0.4, -1.0));\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(-480, -30, -420), Vector3(0.3, -0.2, 1.0));\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(40, -35, 620), Vector3(-0.2, 0.3, -1.0));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(-420, 35, 340), Vector3(0.5, -0.3, -0.8));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(440, -25, -360), Vector3(-0.5, 0.2, 0.8));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(-580, 15, 40), Vector3(1.0, -0.2, 0.1));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(560, 25, -120), Vector3(-1.0, 0.1, 0.2));\r\n"
        "LoadCloud(\"cl_round_s.cld\", Vector3(240, 50, 280), Vector3(-0.3, -0.5, -0.7));\r\n"
        "LoadCloud(\"cl_round_s.cld\", Vector3(-260, -40, 260), Vector3(0.3, 0.4, -0.7));\r\n"
        "LoadCloud(\"as_round_l.cld\", Vector3(480, -10, -60), Vector3(-0.8, 0.1, 0.4));\r\n"
        "LoadCloud(\"as_round_m.cld\", Vector3(-510, 15, 160), Vector3(0.7, -0.2, -0.5));\r\n"
        "LoadCloud(\"as_round_s.cld\", Vector3(-290, -15, 430), Vector3(0.4, 0.2, -0.9));\r\n"
        "LoadCloud(\"as_round_s.cld\", Vector3(330, -20, -410), Vector3(-0.4, 0.1, 0.9));\r\n"
        "LoadCloud(\"tech_round_s.cld\", Vector3(-310, 5, 400), Vector3(0.6, 0.1, -0.8));\r\n\r\n"
        "-- Bramy Skokowe (strefa centralna |x|<=260, |z|<=160 pozostaje wolna dla flot)\r\n"
        "mp_portal_north = CreatePortal(\"Portal\", \" \", Vector3(0, 0, 540), Vector3(0, 0, -1));\r\n"
        "mp_portal_south = CreatePortal(\"Portal\", \" \", Vector3(0, 0, -540), Vector3(0, 0, 1));\r\n\r\n"
        "-- Stacje i posterunki sektora\r\n"
        "mp_st_patrol = CreateCarcass(\"PStation_02\", Vector3(-390, -15, -340), Vector3(1, 0, 1));\r\n"
        "mp_shop_station = CreateCarcass(\"NormalMarketStation\", Vector3(-390, -15, -340), Vector3(1, 0, 1));\r\n"
        "if mp_shop_station then\r\n"
        "  mp_shop_station:SetName(\"MP_SHOP_STATION\");\r\n"
        "  local shopMods = {\r\n"
        "    {\"CG1\", 6}, {\"CG2\", 6}, {\"HC1\", 6}, {\"HC2\", 6}, {\"LC1\", 6}, {\"LC2\", 4},\r\n"
        "    {\"VC1\", 6}, {\"VC2\", 4}, {\"AC1\", 6}, {\"AC2\", 4}, {\"AC3\", 2}, {\"PC1\", 4},\r\n"
        "    {\"DF\", 12}, {\"MM\", 12}, {\"SRM1\", 12}, {\"SRM2\", 10}, {\"SRM3\", 6},\r\n"
        "    {\"LRM1\", 12}, {\"LRM2\", 10}, {\"LRM3\", 6}, {\"T1\", 6}, {\"MIRV1\", 4},\r\n"
        "    {\"Turret_BG1\", 4}, {\"Turret_BG2\", 4}, {\"Turret_BG3\", 4}, {\"Turret_BG4\", 4},\r\n"
        "    {\"Turret_BG5\", 4}, {\"Turret_BG6\", 3}, {\"Turret_BG7\", 3}, {\"Turret_BG8\", 3},\r\n"
        "    {\"Turret_BG9\", 2}, {\"Turret_BG10\", 2}, {\"Turret_BG11\", 2},\r\n"
        "    {\"ShAmp1\", 6}, {\"ShAmp2\", 4}, {\"ECM1\", 6}, {\"ECM2\", 4}, {\"ECM3\", 2},\r\n"
        "    {\"LRS1\", 6}, {\"LRS2\", 4}, {\"LRS3\", 2}, {\"EngBoost1\", 6}, {\"EngBoost2\", 4},\r\n"
        "    {\"EngAmp1\", 6}, {\"EngAmp2\", 4}, {\"RBot1\", 6}, {\"RBot2\", 4},\r\n"
        "    {\"RNBot1\", 6}, {\"RNBot2\", 4}, {\"WBoost1\", 6}, {\"WBoost2\", 4},\r\n"
        "    {\"AMS1\", 4}, {\"AMS2\", 2}, {\"Stealth1\", 4}, {\"Stealth2\", 2}, {\"CloD1\", 4}, {\"CloD2\", 2},\r\n"
        "    {\"BS_LRS1\", 2}, {\"BS_LRS2\", 2}, {\"BS_LRS3\", 1},\r\n"
        "    {\"BS_ECM1\", 2}, {\"BS_ECM2\", 2}, {\"BS_ECM3\", 1},\r\n"
        "    {\"BS_ShAmp1\", 2}, {\"BS_ShAmp2\", 2}, {\"BS_ShAmp3\", 1},\r\n"
        "    {\"BS_RBot1\", 2}, {\"BS_RBot2\", 2}, {\"BS_RBot3\", 1},\r\n"
        "  };\r\n"
        "  for _, item in shopMods do\r\n"
        "    mp_shop_station:AddModuleToInventory(item[1], item[2]);\r\n"
        "  end\r\n"
        "  local shopShips = {\r\n"
        "    \"Excalibur_pl0\", \"Naginata_pl0\", \"Hammerhead_pl0\",\r\n"
        "    \"Raptor_pl0\", \"Bident_pl0\", \"Stormcrow_pl0\", \"Trident_pl0\",\r\n"
        "  };\r\n"
        "  for _, sh in shopShips do\r\n"
        "    mp_shop_station:AddShipToInventory(sh, 2);\r\n"
        "  end\r\n"
        "end\r\n"
        "mp_prop_q1   = CreateCarcass(\"HM_Queen_uss\", Vector3(-365, -22, -315), Vector3(0.9, 0, 0.4));\r\n"
        "mp_prop_q2   = CreateCarcass(\"HM_Queen_01\", Vector3(-410, -8, -320), Vector3(0.4, 0, -0.9));\r\n"
        "mp_prop_b1   = CreateCarcass(\"buoy_1\", Vector3(-340, 0, -290), Vector3(0, 1, 0));\r\n\r\n"
        "mp_st_mining = CreateCarcass(\"Mining_station\", Vector3(470, 10, -75), Vector3(-1, 0, 0.3));\r\n"
        "mp_prop_cm1  = CreateCarcass(\"CargoModule_01\", Vector3(435, -8, -50), Vector3(-0.8, 0, 0.5));\r\n"
        "mp_prop_cm2  = CreateCarcass(\"CargoModule_01\", Vector3(455, 15, -110), Vector3(-0.9, 0, 0.2));\r\n"
        "mp_prop_b2   = CreateCarcass(\"buoy_1\", Vector3(410, 0, -75), Vector3(0, 1, 0));\r\n\r\n"
        "mp_st_obs    = CreateCarcass(\"OBSERVATORY_ASTEROID\", Vector3(-510, 20, 150), Vector3(1, 0, -0.4));\r\n"
        "mp_prop_rp   = CreateCarcass(\"radiopod\", Vector3(-465, 25, 130), Vector3(0.8, 0.2, -0.5));\r\n"
        "mp_prop_fg   = CreateCarcass(\"field_generator\", Vector3(-485, 5, 190), Vector3(0.6, -0.1, -0.8));\r\n\r\n"
        "-- Pole wraków (północny zachód)\r\n"
        "mp_wr_nw1 = CreateCarcass(\"Stone_Arrow_destroyed\", Vector3(-300, -10, 410), Vector3(0.7, 0.2, -0.6));\r\n"
        "mp_wr_nw2 = CreateCarcass(\"pirat_mothership_arba_destroyed\", Vector3(-345, 14, 375), Vector3(-0.6, -0.1, 0.8));\r\n"
        "mp_wr_nw3 = CreateCarcass(\"butcher_pirat_destroyed\", Vector3(-280, -22, 445), Vector3(0.4, 0.3, 0.8));\r\n"
        "mp_wr_nw4 = CreateCarcass(\"Broken_station\", Vector3(-370, -5, 445), Vector3(0.9, -0.2, 0.3));\r\n"
        "mp_wr_nw5 = CreateCarcass(\"Stone_Arrow_garbage\", Vector3(-320, 18, 465), Vector3(-0.5, 0.4, -0.7));\r\n"
        "mp_wr_nw6 = CreateCarcass(\"Chimera_garbage\", Vector3(-270, 8, 370), Vector3(0.8, -0.3, -0.4));\r\n\r\n"
        "-- Pole wraków (południowy wschód)\r\n"
        "mp_wr_se1 = CreateCarcass(\"Arba_destroyed\", Vector3(340, -15, -390), Vector3(-0.7, 0.1, 0.7));\r\n"
        "mp_wr_se2 = CreateCarcass(\"p_station2_destroyed\", Vector3(385, 12, -430), Vector3(0.5, -0.2, -0.8));\r\n"
        "mp_wr_se3 = CreateCarcass(\"Btransport_destroyed\", Vector3(315, -26, -355), Vector3(-0.4, 0.3, 0.9));\r\n"
        "mp_wr_se4 = CreateCarcass(\"butcher_destroyed\", Vector3(360, 22, -350), Vector3(0.9, 0.1, 0.4));\r\n"
        "mp_wr_se5 = CreateCarcass(\"MS2_destroyed\", Vector3(295, 5, -425), Vector3(-0.8, -0.2, 0.5));\r\n"
        "mp_wr_se6 = CreateCarcass(\"field_generator\", Vector3(330, -8, -445), Vector3(0.2, 0.5, -0.8));\r\n\r\n"
        "-- Pasy asteroid (Wschodni pas wydobywczy)\r\n"
        "mp_ast_e01 = CreateCarcass(\"Asteroid_05\", Vector3(455, -18, -210), Vector3(-1, 0.5, 0.3));\r\n"
        "mp_ast_e02 = CreateCarcass(\"Asteroid_06\", Vector3(515, 22, -170), Vector3(0.4, -0.8, 0.5));\r\n"
        "mp_ast_e03 = CreateCarcass(\"Asteroid_08\", Vector3(565, -28, -120), Vector3(-0.6, 0.3, -0.7));\r\n"
        "mp_ast_e04 = CreateCarcass(\"Asteroid_04\", Vector3(590, 14, -40), Vector3(0.8, 0.4, -0.3));\r\n"
        "mp_ast_e05 = CreateCarcass(\"Asteroid_01\", Vector3(625, -12, 35), Vector3(-0.5, -0.6, 0.8));\r\n"
        "mp_ast_e06 = CreateCarcass(\"Asteroid_02\", Vector3(540, 32, 70), Vector3(0.9, -0.2, 0.4));\r\n"
        "mp_ast_e07 = CreateCarcass(\"Asteroid_09\", Vector3(485, -34, 110), Vector3(-0.3, 0.9, -0.2));\r\n"
        "mp_ast_e08 = CreateCarcass(\"Asteroid_10\", Vector3(605, 8, -195), Vector3(0.6, 0.7, 0.2));\r\n"
        "mp_ast_e09 = CreateCarcass(\"Asteroid_min\", Vector3(450, 26, 20), Vector3(-0.8, 0.2, -0.5));\r\n"
        "mp_ast_e10 = CreateCarcass(\"Asteroid_12\", Vector3(635, -22, 115), Vector3(0.3, -0.5, 0.8));\r\n\r\n"
        "-- Pasy asteroid (Zachodni klaster obserwacyjny)\r\n"
        "mp_ast_w01 = CreateCarcass(\"Asteroid_radio\", Vector3(-435, 32, 65), Vector3(0.7, -0.4, 0.5));\r\n"
        "mp_ast_w02 = CreateCarcass(\"Asteroid_07\", Vector3(-480, -24, 95), Vector3(-0.9, 0.3, 0.2));\r\n"
        "mp_ast_w03 = CreateCarcass(\"Asteroid_11\", Vector3(-555, 38, 125), Vector3(0.4, 0.8, -0.4));\r\n"
        "mp_ast_w04 = CreateCarcass(\"Asteroid_05\", Vector3(-610, -18, 185), Vector3(-0.6, -0.5, 0.6));\r\n"
        "mp_ast_w05 = CreateCarcass(\"Asteroid_02\", Vector3(-575, -28, 245), Vector3(0.8, 0.2, -0.5));\r\n"
        "mp_ast_w06 = CreateCarcass(\"Asteroid_04\", Vector3(-470, 12, 265), Vector3(-0.4, 0.6, 0.7));\r\n"
        "mp_ast_w07 = CreateCarcass(\"Asteroid_06\", Vector3(-425, -16, 205), Vector3(0.5, -0.7, -0.4));\r\n"
        "mp_ast_w08 = CreateCarcass(\"Asteroid_08\", Vector3(-630, 14, 75), Vector3(-0.7, 0.5, 0.3));\r\n"
        "mp_ast_w09 = CreateCarcass(\"Asteroid_01\", Vector3(-525, -8, 45), Vector3(0.3, -0.4, 0.8));\r\n"
        "mp_ast_w10 = CreateCarcass(\"Asteroid_12\", Vector3(-620, 28, 275), Vector3(-0.2, 0.9, -0.3));\r\n\r\n"
        "-- Północno-wschodni pas graniczny\r\n"
        "mp_ast_n01 = CreateCarcass(\"Asteroid_01\", Vector3(295, -22, 305), Vector3(0.6, 0.5, -0.5));\r\n"
        "mp_ast_n02 = CreateCarcass(\"Asteroid_05\", Vector3(350, 18, 345), Vector3(-0.8, 0.3, 0.4));\r\n"
        "mp_ast_n03 = CreateCarcass(\"Asteroid_07\", Vector3(420, -28, 390), Vector3(0.4, -0.6, 0.7));\r\n"
        "mp_ast_n04 = CreateCarcass(\"Asteroid_09\", Vector3(480, 26, 430), Vector3(-0.5, 0.7, -0.4));\r\n"
        "mp_ast_n05 = CreateCarcass(\"Asteroid_02\", Vector3(315, 34, 420), Vector3(0.9, -0.2, 0.3));\r\n"
        "mp_ast_n06 = CreateCarcass(\"Asteroid_10\", Vector3(385, -14, 465), Vector3(-0.3, -0.8, 0.5));\r\n"
        "mp_ast_n07 = CreateCarcass(\"Asteroid_04\", Vector3(530, -8, 355), Vector3(0.7, 0.4, -0.6));\r\n"
        "mp_ast_n08 = CreateCarcass(\"Asteroid_11\", Vector3(455, 38, 315), Vector3(-0.6, 0.2, 0.7));\r\n\r\n"
        "-- Południowo-zachodni pas graniczny\r\n"
        "mp_ast_s01 = CreateCarcass(\"Asteroid_06\", Vector3(-290, 22, -275), Vector3(-0.7, 0.4, 0.5));\r\n"
        "mp_ast_s02 = CreateCarcass(\"Asteroid_08\", Vector3(-335, -30, -395), Vector3(0.5, -0.7, -0.4));\r\n"
        "mp_ast_s03 = CreateCarcass(\"Asteroid_01\", Vector3(-455, 16, -295), Vector3(-0.4, 0.6, -0.6));\r\n"
        "mp_ast_s04 = CreateCarcass(\"Asteroid_12\", Vector3(-490, -24, -415), Vector3(0.8, 0.3, 0.4));\r\n"
        "mp_ast_s05 = CreateCarcass(\"Asteroid_04\", Vector3(-315, -14, -460), Vector3(-0.6, -0.5, 0.6));\r\n"
        "mp_ast_s06 = CreateCarcass(\"Asteroid_09\", Vector3(-425, 28, -475), Vector3(0.3, 0.8, -0.5));\r\n"
        "mp_ast_s07 = CreateCarcass(\"Asteroid_02\", Vector3(-515, -10, -340), Vector3(-0.9, 0.2, 0.3));\r\n"
        "mp_ast_s08 = CreateCarcass(\"Asteroid_min\", Vector3(-360, 12, -265), Vector3(0.6, -0.4, 0.7));\r\n\r\n"
        "-- Punkty nawigacyjne i szlaki taktyczne\r\n"
        "mp_nav_north    = CreateNavPoint(\"Brama Północna\", Vector3(0, 0, 540), \"nav_portal.dds\", RGB(255, 120, 90), mp_portal_north);\r\n"
        "mp_nav_south    = CreateNavPoint(\"Brama Południowa\", Vector3(0, 0, -540), \"nav_portal.dds\", RGB(255, 120, 90), mp_portal_south);\r\n"
        "mp_nav_patrol   = CreateNavPoint(\"Stacja Handlowa Bastion-7\", Vector3(-390, -15, -340), \"nav_PStation_02.dds\", RGB(255, 215, 90), mp_st_patrol);\r\n"
        "mp_nav_mining   = CreateNavPoint(\"Kopalnia Korynt-Beta\", Vector3(470, 10, -75), \"nav_Mining_station.dds\", RGB(160, 220, 160), mp_st_mining);\r\n"
        "mp_nav_obs      = CreateNavPoint(\"Obserwatorium\", Vector3(-510, 20, 150), \"nav_OBSERVATORY_ASTEROID.dds\", RGB(180, 180, 255), mp_st_obs);\r\n"
        "mp_nav_wreck    = CreateNavPoint(\"Wrakowisko Północne\", Vector3(-300, -10, 410), \"nav_Broken_station.dds\", RGB(220, 180, 110), mp_wr_nw4);\r\n"
        "mp_nav_wreck_se = CreateNavPoint(\"Cmentarzysko Konwoju\", Vector3(340, -15, -390), \"nav_arba_destroy.dds\", RGB(220, 175, 100), mp_wr_se1);\r\n"
        "mp_nav_belt_e   = CreateNavPoint(\"Pas Asteroid (Wschód)\", Vector3(565, -28, -120), \"nav_Asteroid_inv.dds\", RGB(190, 200, 210), mp_ast_e03);\r\n"
        "mp_nav_buoy     = CreateNavPoint(\"Boja Nawigacyjna Alfa\", Vector3(-340, 0, -290), \"nav_buoy_station.dds\", RGB(100, 220, 240), mp_prop_b1);\r\n"
        "mp_nav_center   = CreateNavPoint(\"Strefa Obrony Baz\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n"
        "CreateLine(mp_nav_north, mp_nav_south, RGB(30, 90, 210), 0.3, TRUE, 0.2, 1);\r\n"
        "CreateLine(mp_nav_patrol, mp_nav_mining, RGB(30, 120, 190), 0.25, TRUE, 0.2, 1);\r\n"
        "CreateLine(mp_nav_patrol, mp_nav_obs, RGB(30, 120, 190), 0.25, TRUE, 0.2, 1);\r\n"
        "CreateLine(mp_nav_mining, mp_nav_north, RGB(180, 140, 40), 0.2, TRUE, 0.2, 1);\r\n\r\n"
        "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
        "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
        "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
        "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
        "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
        "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n\r\n"
        "AddMusicToPlayList(\"Ambient_17\");\r\n"
        "AddMusicToPlayList(\"Ambient_18\");\r\n"
        "StartPlayList();\r\n"
        "AddMusicToBattlePlayList(\"Battle_5\");\r\n"
        "AddMusicToBattlePlayList(\"Battle_1\");\r\n\r\n"
        "-- Dynamiczne znaczniki bossów i okrętów bazowych na mapie taktycznej\r\n"
        "mp_boss_navs = {};\r\n"
        "mp_boss_nav_count = 0;\r\n\r\n"
        "function MP_ClearBossNavs()\r\n"
        "  for i = 1, mp_boss_nav_count do\r\n"
        "    local n = mp_boss_navs[i];\r\n"
        "    if n and n.Delete then\r\n"
        "      n:Delete();\r\n"
        "    end\r\n"
        "  end\r\n"
        "  mp_boss_navs = {};\r\n"
        "  mp_boss_nav_count = 0;\r\n"
        "end\r\n\r\n"
        "function MP_AddBossNav(label, pos, icon, shipObj)\r\n"
        "  if not CreateNavPoint then return end\r\n"
        "  local n = CreateNavPoint(label, pos, icon, RGB(255, 70, 55), shipObj);\r\n"
        "  if n then\r\n"
        "    mp_boss_nav_count = mp_boss_nav_count + 1;\r\n"
        "    mp_boss_navs[mp_boss_nav_count] = n;\r\n"
        "  end\r\n"
        "end\r\n\r\n"
        "-- Trwali piloci narratora do nieblokujących dialogów radiowych\r\n"
        "mp_dlg_hero    = CreatePilot(\"Hero\");\r\n"
        "mp_dlg_ace     = CreatePilot(\"Ace\");\r\n"
        "mp_dlg_astra   = CreatePilot(\"Astra\");\r\n"
        "mp_dlg_corsair = CreatePilot(\"Corsair\");\r\n"
        "mp_dlg_phantom = CreatePilot(\"Phantom\");\r\n"
        "mp_dlg_viper   = CreatePilot(\"Viper\");\r\n"
        "mp_dlg_base    = CreatePilot(\"BasePilot\");\r\n"
        "mp_dlg_pirate  = CreatePilot(\"PirateCaptain\");\r\n"
        "mp_dlg_admiral = CreatePilot(\"PirateAdmiral\");\r\n\r\n"
        "mp_dlg_queue = {};\r\n"
        "mp_dlg_idx = 0;\r\n\r\n"
        "function MP_DialogNext()\r\n"
        "  mp_dlg_idx = mp_dlg_idx + 1;\r\n"
        "  local item = mp_dlg_queue[mp_dlg_idx];\r\n"
        "  if item and item[1] then\r\n"
        "    item[1]:Message(item[2], item[3], \"MP_DialogNext\");\r\n"
        "  end\r\n"
        "end\r\n\r\n"
        "function MP_PlayDialog(lines)\r\n"
        "  mp_dlg_queue = lines or {};\r\n"
        "  mp_dlg_idx = 0;\r\n"
        "  MP_DialogNext();\r\n"
        "end\r\n\r\n"
        "function MP_OnDockShopYes()\r\n"
        "  if MP_NativeDockYes then MP_NativeDockYes() end\r\n"
        "end\r\n\r\n"
        "function MP_OnDockShopNo()\r\n"
        "  if MP_NativeDockNo then MP_NativeDockNo() end\r\n"
        "end\r\n\r\n"
        "function MP_OnMatchEndOK()\r\n"
        "  if MP_ReturnToLobby then MP_ReturnToLobby() else Exit() end\r\n"
        "end\r\n\r\n"
        "function Case_Eject(pilot)\r\n"
        "  local side = pilot:GetSide()\r\n"
        "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
        "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
        "  end\r\n"
        "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
        "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
        "end\r\n\r\n"
        "function OnStartGame()\r\n"
        "end\r\n";

    const std::string arenaScriptCp1250 = Utf8ToCp1250(kArenaScriptUtf8);
    const bool ok1 = WriteTextFileAtomic(dirArena + "\\level.lst", kLevelLst);
    const bool ok2 = WriteTextFileAtomic(dirArena + "\\arena.script", arenaScriptCp1250.c_str());
    return ok1 && ok2;
}

bool VfsFileExistsSEH(const char* path) {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return false;
        void* vfs = *reinterpret_cast<void* const*>(root + 0x08);
        if (!vfs) return false;
        auto fnExists = reinterpret_cast<FnVfsExists>(kAddrVfsFileExists);
        return fnExists(vfs, path) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool StartLevelAndEnterGameSEH(void* worldMgr, const char* levelName) {
    __try {
        if (!worldMgr || !levelName || !g_origSetState) return false;
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(worldMgr) + 0x16C) = 1u;
        auto fnStart = reinterpret_cast<FnStartLevel>(kAddrStartLevel);
        fnStart(worldMgr, levelName, 1);
        if (g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(worldMgr) + 0x1B4) = 0u;
        }
        MpHooks::CleanupStaleLevelEffects();
        g_origSetState(reinterpret_cast<uint8_t*>(worldMgr) + 0x11C, kStateLoadLevel);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsLuaStateAliveSEH() {
    __try {
        return *reinterpret_cast<void* const*>(kAddrLuaState) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace swmp::hooks_detail

namespace swmp {

using namespace hooks_detail;

bool MpHooks::SpawnSkirmishArena(uint32_t arenaSeq, ArenaPreset preset, bool isHost, const float center[3]) {
    g_lootNameByPtr.clear();
    struct ArenaShipSpec {
        const char* hull;
        const char* pilot;
        float       xDist;
        float       zOff;
        bool        ownFlight;
    };

    static constexpr ArenaShipSpec kFighters4v4[] = {
        { "Excalibur_pl1", "PirateCaptain", 140.0f, -27.0f, false },
        { "Naginata_pl1",  "PirateTough",   140.0f,  -9.0f, false },
        { "Naginata_pl1",  "PirateTough",   140.0f,   9.0f, false },
        { "Yari_pl1",      "PirateTough",   140.0f,  27.0f, false },
    };
    static constexpr ArenaShipSpec kMothershipEscort[] = {
        { "Mothership",     "PirateAdmiral", 185.0f,   0.0f, true  },
        { "Excalibur_pl2",  "NAVYAce",       135.0f, -30.0f, false },
        { "Naginata_pl2",   "NAVYOfficer",   135.0f, -10.0f, false },
        { "Raptor_pl1",     "NAVYOfficer",   135.0f,  10.0f, false },
        { "Hammerhead_pl1", "NAVYPilot",     135.0f,  30.0f, false },
    };
    static constexpr ArenaShipSpec kMissileHeavy4v4[] = {
        { "Gunslinger_pl2", "NAVYAce",     175.0f, -33.0f, false },
        { "Tiger_pl1",      "NAVYAce",     175.0f, -11.0f, false },
        { "Bident_pl1",     "NAVYOfficer", 175.0f,  11.0f, false },
        { "Hrimturs_nav3",  "NAVYOfficer", 175.0f,  33.0f, false },
    };
    static constexpr ArenaShipSpec kCorvetteClash4v4[] = {
        { "Butcher_pl1",    "PirateAdmiral", 205.0f, -24.0f, true  },
        { "Cavalier_pat1",  "NAVYAce",       205.0f,  24.0f, true  },
        { "Trident_uss1",   "NAVYAce",       160.0f, -18.0f, false },
        { "Gunslinger_pl2", "NAVYOfficer",   160.0f,  18.0f, false },
    };

    const ArenaShipSpec* specs = kFighters4v4;
    size_t count = sizeof(kFighters4v4) / sizeof(kFighters4v4[0]);
    const ArenaPreset safePreset = ClampArenaPreset(static_cast<uint8_t>(preset));
    if (safePreset == ArenaPreset::CoopPirateWaves) {
        static constexpr ArenaShipSpec kCoopFleet[] = {
            { "Mothership",     "PirateAdmiral", 0.0f,  0.0f, true  },
            { "Excalibur_pl2",  "NAVYAce",       0.0f, 45.0f, false },
            { "Naginata_pl2",   "NAVYOfficer",   0.0f, 45.0f, false },
            { "Raptor_pl1",     "NAVYOfficer",   0.0f, 45.0f, false },
            { "Hammerhead_pl1", "NAVYPilot",     0.0f, 45.0f, false },
        };
        const size_t n = sizeof(kCoopFleet) / sizeof(kCoopFleet[0]);
        FleetTransfer::ClearRuntimeHullTemplates();
        std::string lua;
        lua.reserve(4096);
        char hdrBuf[2048] = {};
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "local cx, cy, cz = %.1f, %.1f, %.1f\n"
            "if mp_ships and mp_ship_count then\n"
            "  for i = 1, mp_ship_count do\n"
            "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
            "  end\n"
            "end\n"
            "mp_ships = {}\n"
            "mp_ship_count = %zu\n"
            "mp_base1 = nil\n"
            "mp_base2 = nil\n"
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "if mp_ally_radars and mp_ally_radar_count then\n"
            "  for i = 1, mp_ally_radar_count do\n"
            "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
            "  end\n"
            "end\n"
            "mp_ally_radars = {}\n"
            "mp_ally_radar_count = 0\n"
            "local aTeam = CreateTeam(\"MP_Ally_Team\")\n"
            "local aGrp  = aTeam:CreateGroup(\"MP_Ally_Group\")\n"
            "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
            "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
            "mp_enemy_grp = eGrp\n"
            "SetInitTeamRelation(pTeam, aTeam, RELATION_FRIEND)\n"
            "SetInitTeamRelation(aTeam, pTeam, RELATION_FRIEND)\n"
            "SetGroupRelation(pGrp, aGrp, RELATION_FRIEND)\n"
            "SetGroupRelation(aGrp, pGrp, RELATION_FRIEND)\n"
            "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
            "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
            "SetInitTeamRelation(aTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, aTeam, RELATION_WAR)\n"
            "SetGroupRelation(aGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, aGrp, RELATION_WAR)\n"
            "local isHost = %d\n"
            "local grp1, grp2\n"
            "if isHost == 1 then grp1 = pGrp; grp2 = aGrp else grp1 = aGrp; grp2 = pGrp end\n"
            "mp_grp1 = grp1; mp_grp2 = grp2; mp_pilots1 = {}; mp_pilots2 = {}\n"
            "local flt1 = nil\n"
            "local flt2 = nil\n"
            "local focusShip = nil\n",
            center[0], center[1], center[2],
            n * 2u,
            isHost ? 1 : 0);
        lua += hdrBuf;

        for (size_t i = 0; i < n; ++i) {
            const ArenaShipSpec& sp = kCoopFleet[i];
            const size_t idx1 = i + 1u;
            const size_t idx2 = n + i + 1u;
            const float x1 = (i == 0) ? -65.0f : (-110.0f + static_cast<float>(i) * 18.0f);
            const float x2 = (i == 0) ?  65.0f : (  20.0f + static_cast<float>(i) * 18.0f);
            char fltLine1[192] = {};
            char fltLine2[192] = {};
            if (sp.ownFlight) {
                std::snprintf(fltLine1, sizeof(fltLine1),
                              "  local bname1 = (isHost == 1) and PLAYER_MOTHERSHIP or \"MP_P1_BASE_%u\"\n"
                              "  local cf1 = grp1:CreateFlight(bname1); cf1:AddShip(s1_%zu)\n"
                              "  mp_base1 = s1_%zu\n",
                              arenaSeq, idx1, idx1);
                std::snprintf(fltLine2, sizeof(fltLine2),
                              "  local bname2 = (isHost == 0) and PLAYER_MOTHERSHIP or \"MP_P2_BASE_%u\"\n"
                              "  local cf2 = grp2:CreateFlight(bname2); cf2:AddShip(s2_%zu)\n"
                              "  mp_base2 = s2_%zu\n",
                              arenaSeq, idx2, idx2);
            } else {
                std::snprintf(fltLine1, sizeof(fltLine1),
                              "  if not flt1 then flt1 = grp1:CreateFlight(\"MP_P1_%u\") end\n  flt1:AddShip(s1_%zu)\n",
                              arenaSeq, idx1);
                std::snprintf(fltLine2, sizeof(fltLine2),
                              "  if not flt2 then flt2 = grp2:CreateFlight(\"MP_P2_%u\") end\n  flt2:AddShip(s2_%zu)\n",
                              arenaSeq, idx2);
            }

            char tagBuf[32] = {};
            std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(1001u + i));
            FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);
            std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(2001u + i));
            FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);

            char lineBuf[1024] = {};
            std::snprintf(
                lineBuf, sizeof(lineBuf),
                "local s1_%zu = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(0, 0, 1))\n"
                "if s1_%zu then\n"
                "  s1_%zu:SetName(\"MP_%u\")\n"
                "  local pl1 = CreatePilot(\"%s\")\n"
                "  if pl1 then mp_pilots1[\"%s\"] = pl1; s1_%zu:AssignPilot(pl1) end\n"
                "%s"
                "  mp_ships[%zu] = s1_%zu\n"
                "  if isHost == 0 then local r = pGrp:CreateShipAttachedRadar(s1_%zu); if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end end\n"
                "  if isHost == 1 and not focusShip then focusShip = s1_%zu end\n"
                "end\n",
                idx1, sp.hull, x1, sp.zOff,
                idx1, idx1, static_cast<unsigned>(1001u + i),
                sp.pilot, sp.pilot, idx1,
                fltLine1,
                idx1, idx1, idx1, idx1);
            lua += lineBuf;

            std::snprintf(
                lineBuf, sizeof(lineBuf),
                "local s2_%zu = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(0, 0, 1))\n"
                "if s2_%zu then\n"
                "  s2_%zu:SetName(\"MP_%u\")\n"
                "  local pl2 = CreatePilot(\"%s\")\n"
                "  if pl2 then mp_pilots2[\"%s\"] = pl2; s2_%zu:AssignPilot(pl2) end\n"
                "%s"
                "  mp_ships[%zu] = s2_%zu\n"
                "  if isHost == 1 then local r = pGrp:CreateShipAttachedRadar(s2_%zu); if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end end\n"
                "  if isHost == 0 and not focusShip then focusShip = s2_%zu end\n"
                "end\n",
                idx2, sp.hull, x2, sp.zOff,
                idx2, idx2, static_cast<unsigned>(2001u + i),
                sp.pilot, sp.pilot, idx2,
                fltLine2,
                idx2, idx2, idx2, idx2);
            lua += lineBuf;
        }

        lua += "if flt1 then flt1:SetFormation(\"shipFormation\") end\n";
        lua += "if flt2 then flt2:SetFormation(\"shipFormation\") end\n";
        lua += "if focusShip then FocusOn(focusShip, Vector3(0, 0.4, -1)) end\n";

        g_coopRadarSharingActive.store(true);
        g_coopRadarScanLogged.store(false);
        g_applyingRemoteDeath = true;
        g_applyingRemoteFlight = true;
        const bool ok = RunLuaString(lua.c_str());
        g_applyingRemoteFlight = false;
        g_applyingRemoteDeath = false;
        if (ok) {
            MP_LOG_INFO("[CO-OP] Spawned Allied Bases #%u (%s side = Player, shared ally radar attached)",
                        arenaSeq, isHost ? "Host Base1" : "Client Base2");
        }
        return ok;
    }

    switch (safePreset) {
    case ArenaPreset::MothershipEscort:
        specs = kMothershipEscort;
        count = sizeof(kMothershipEscort) / sizeof(kMothershipEscort[0]);
        break;
    case ArenaPreset::MissileHeavy4v4:
        specs = kMissileHeavy4v4;
        count = sizeof(kMissileHeavy4v4) / sizeof(kMissileHeavy4v4[0]);
        break;
    case ArenaPreset::CorvetteClash4v4:
        specs = kCorvetteClash4v4;
        count = sizeof(kCorvetteClash4v4) / sizeof(kCorvetteClash4v4[0]);
        break;
    default:
        break;
    }

    std::string lua;
    lua.reserve(4096);
    char hdrBuf[1536] = {};
    std::snprintf(
        hdrBuf, sizeof(hdrBuf),
        "local cx, cy, cz = %.1f, %.1f, %.1f\n"
        "if mp_ships and mp_ship_count then\n"
        "  for i = 1, mp_ship_count do\n"
        "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
        "  end\n"
        "end\n"
        "mp_ships = {}\n"
        "mp_ship_count = %zu\n"
        "local pTeam = CreateTeam(PLAYER_TEAM)\n"
        "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
        "if mp_ally_radars and mp_ally_radar_count then\n"
        "  for i = 1, mp_ally_radar_count do\n"
        "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
        "  end\n"
        "end\n"
        "mp_ally_radars = {}\n"
        "mp_ally_radar_count = 0\n"
        "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
        "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
        "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
        "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
        "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
        "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
        "local isHost = %d\n"
        "local grp1, grp2\n"
        "if isHost == 1 then grp1 = pGrp; grp2 = eGrp else grp1 = eGrp; grp2 = pGrp end\n"
        "local flt1 = nil\n"
        "local flt2 = nil\n"
        "local focusShip = nil\n",
        center[0], center[1], center[2],
        count * 2u,
        isHost ? 1 : 0);
    lua += hdrBuf;

    for (size_t i = 0; i < count; ++i) {
        const ArenaShipSpec& sp = specs[i];
        const size_t idx1 = i + 1u;
        const size_t idx2 = count + i + 1u;
        char tagBuf[32] = {};
        std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(1001u + i));
        FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);
        std::snprintf(tagBuf, sizeof(tagBuf), "MP_%u", static_cast<unsigned>(2001u + i));
        FleetTransfer::RegisterRuntimeHullTemplate(tagBuf, sp.hull);
        char flight1Line[192] = {};
        char flight2Line[192] = {};
        if (sp.ownFlight) {
            if (safePreset == ArenaPreset::MothershipEscort && i == 0) {
                std::snprintf(flight1Line, sizeof(flight1Line),
                              "  local cf1 = grp1:CreateFlight((isHost == 1) and PLAYER_MOTHERSHIP or \"MP_P1_C%zu_%u\"); cf1:AddShip(s1_%zu)\n",
                              idx1, arenaSeq, idx1);
                std::snprintf(flight2Line, sizeof(flight2Line),
                              "  local cf2 = grp2:CreateFlight((isHost == 0) and PLAYER_MOTHERSHIP or \"MP_P2_C%zu_%u\"); cf2:AddShip(s2_%zu)\n",
                              idx1, arenaSeq, idx2);
            } else {
                std::snprintf(flight1Line, sizeof(flight1Line),
                              "  local cf1 = grp1:CreateFlight(\"MP_P1_C%zu_%u\"); cf1:AddShip(s1_%zu)\n",
                              idx1, arenaSeq, idx1);
                std::snprintf(flight2Line, sizeof(flight2Line),
                              "  local cf2 = grp2:CreateFlight(\"MP_P2_C%zu_%u\"); cf2:AddShip(s2_%zu)\n",
                              idx1, arenaSeq, idx2);
            }
        } else {
            std::snprintf(flight1Line, sizeof(flight1Line),
                          "  if not flt1 then flt1 = grp1:CreateFlight(\"MP_P1_%u\") end\n  flt1:AddShip(s1_%zu)\n",
                          arenaSeq, idx1);
            std::snprintf(flight2Line, sizeof(flight2Line),
                          "  if not flt2 then flt2 = grp2:CreateFlight(\"MP_P2_%u\") end\n  flt2:AddShip(s2_%zu)\n",
                          arenaSeq, idx2);
        }

        char lineBuf[1024] = {};

        // Fleet 1 (left side, facing +X)
        std::snprintf(
            lineBuf, sizeof(lineBuf),
            "local s1_%zu = CreateCarcass(\"%s\", Vector3(cx - %.1f, cy, cz + (%.1f)), Vector3(1, 0, 0))\n"
            "if s1_%zu then\n"
            "  s1_%zu:SetName(\"MP_%u\")\n"
            "  local pl1 = CreatePilot(\"%s\")\n"
            "  if pl1 then s1_%zu:AssignPilot(pl1) end\n"
            "%s"
            "  mp_ships[%zu] = s1_%zu\n"
            "  if isHost == 1 and not focusShip then focusShip = s1_%zu end\n"
            "end\n",
            idx1, sp.hull, sp.xDist, sp.zOff,
            idx1, idx1, static_cast<unsigned>(1001u + i),
            sp.pilot, idx1,
            flight1Line,
            idx1, idx1, idx1);
        lua += lineBuf;

        // Fleet 2 (right side, facing -X)
        std::snprintf(
            lineBuf, sizeof(lineBuf),
            "local s2_%zu = CreateCarcass(\"%s\", Vector3(cx + %.1f, cy, cz + (%.1f)), Vector3(-1, 0, 0))\n"
            "if s2_%zu then\n"
            "  s2_%zu:SetName(\"MP_%u\")\n"
            "  local pl2 = CreatePilot(\"%s\")\n"
            "  if pl2 then s2_%zu:AssignPilot(pl2) end\n"
            "%s"
            "  mp_ships[%zu] = s2_%zu\n"
            "  if isHost == 0 and not focusShip then focusShip = s2_%zu end\n"
            "end\n",
            idx2, sp.hull, sp.xDist, sp.zOff,
            idx2, idx2, static_cast<unsigned>(2001u + i),
            sp.pilot, idx2,
            flight2Line,
            idx2, idx2, idx2);
        lua += lineBuf;
    }

    lua += "if flt1 then flt1:SetFormation(\"shipFormation\") end\n";
    lua += "if flt2 then flt2:SetFormation(\"shipFormation\") end\n";
    lua += "if focusShip then FocusOn(focusShip, Vector3(0, 0.35, -1)) end\n";

    g_coopRadarSharingActive.store(false);
    g_applyingRemoteDeath = true;
    g_applyingRemoteFlight = true;
    const bool ok = RunLuaString(lua.c_str());
    g_applyingRemoteFlight = false;
    g_applyingRemoteDeath = false;
    if (ok) {
        MP_LOG_INFO("[ARENA] Spawned 1v1 #%u [%s] (%s side = Player)",
                    arenaSeq, ArenaPresetLabel(safePreset), isHost ? "Host Fleet1" : "Client Fleet2");
    }
    return ok;
}

bool MpHooks::SpawnCustomMatch(uint32_t arenaSeq, ArenaPreset preset, bool isHost, const float center[3],
                               const PlayerFleetConfig& p1In, const PlayerFleetConfig& p2In) {
    PlayerFleetConfig p1 = p1In;
    PlayerFleetConfig p2 = p2In;
    SanitizeFleetConfig(p1);
    SanitizeFleetConfig(p2);

    const bool isCoop = IsCoopPreset(preset);

    FleetTransfer::ClearRuntimeHullTemplates();
    std::string lua;
    lua.reserve(16384);
    g_lootNameByPtr.clear();
    char hdrBuf[2048] = {};
    if (isCoop) {
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "local cx, cy, cz = %.1f, %.1f, %.1f\n"
            "if mp_ships and mp_ship_count then\n"
            "  for i = 1, mp_ship_count do\n"
            "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
            "  end\n"
            "end\n"
            "mp_ships = {}\n"
            "mp_ship_count = 0\n"
            "mp_base1 = nil\n"
            "mp_base2 = nil\n"
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "if mp_ally_radars and mp_ally_radar_count then\n"
            "  for i = 1, mp_ally_radar_count do\n"
            "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
            "  end\n"
            "end\n"
            "mp_ally_radars = {}\n"
            "mp_ally_radar_count = 0\n"
            "local aTeam = CreateTeam(\"MP_Ally_Team\")\n"
            "local aGrp  = aTeam:CreateGroup(\"MP_Ally_Group\")\n"
            "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
            "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
            "mp_enemy_grp = eGrp\n"
            "SetInitTeamRelation(pTeam, aTeam, RELATION_FRIEND)\n"
            "SetInitTeamRelation(aTeam, pTeam, RELATION_FRIEND)\n"
            "SetGroupRelation(pGrp, aGrp, RELATION_FRIEND)\n"
            "SetGroupRelation(aGrp, pGrp, RELATION_FRIEND)\n"
            "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
            "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
            "SetInitTeamRelation(aTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, aTeam, RELATION_WAR)\n"
            "SetGroupRelation(aGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, aGrp, RELATION_WAR)\n"
            "local isHost = %d\n"
            "local grp1, grp2\n"
            "if isHost == 1 then grp1 = pGrp; grp2 = aGrp else grp1 = aGrp; grp2 = pGrp end\n"
            "mp_grp1 = grp1; mp_grp2 = grp2; mp_pilots1 = {}; mp_pilots2 = {}\n"
            "local flt1 = nil\n"
            "local flt2 = nil\n"
            "local focusShip = nil\n",
            center[0], center[1], center[2],
            isHost ? 1 : 0);
    } else {
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "local cx, cy, cz = %.1f, %.1f, %.1f\n"
            "if mp_ships and mp_ship_count then\n"
            "  for i = 1, mp_ship_count do\n"
            "    if mp_ships[i] and mp_ships[i]:IsAlive() then mp_ships[i]:SetHP(0) end\n"
            "  end\n"
            "end\n"
            "mp_ships = {}\n"
            "mp_ship_count = 0\n"
            "mp_base1 = nil\n"
            "mp_base2 = nil\n"
            "local pTeam = CreateTeam(PLAYER_TEAM)\n"
            "local pGrp  = pTeam:CreateGroup(PLAYER_GROUP)\n"
            "if mp_ally_radars and mp_ally_radar_count then\n"
            "  for i = 1, mp_ally_radar_count do\n"
            "    if mp_ally_radars[i] then pGrp:DeleteRadar(mp_ally_radars[i]) end\n"
            "  end\n"
            "end\n"
            "mp_ally_radars = {}\n"
            "mp_ally_radar_count = 0\n"
            "local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
            "local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
            "SetInitTeamRelation(pTeam, eTeam, RELATION_WAR)\n"
            "SetInitTeamRelation(eTeam, pTeam, RELATION_WAR)\n"
            "SetGroupRelation(pGrp, eGrp, RELATION_WAR)\n"
            "SetGroupRelation(eGrp, pGrp, RELATION_WAR)\n"
            "local isHost = %d\n"
            "local grp1, grp2\n"
            "if isHost == 1 then grp1 = pGrp; grp2 = eGrp else grp1 = eGrp; grp2 = pGrp end\n"
            "mp_grp1 = grp1; mp_grp2 = grp2; mp_pilots1 = {}; mp_pilots2 = {}\n"
            "local flt1 = nil\n"
            "local flt2 = nil\n"
            "local focusShip = nil\n",
            center[0], center[1], center[2],
            isHost ? 1 : 0);
    }
    lua += hdrBuf;

    auto appendModuleLine = [&lua](const char* modXml) {
        if (!modXml || !modXml[0]) return;
        char modBuf[128] = {};
        std::snprintf(modBuf, sizeof(modBuf), "    s:AddModule(\"%s\")\n", modXml);
        lua += modBuf;
    };

    auto emitPlayerFleet = [&](int playerNum, const PlayerFleetConfig& cfg) {
        const unsigned baseNetId = (playerNum == 1) ? 1001u : 2001u;
        const char* grpVar = (playerNum == 1) ? "grp1" : "grp2";
        const char* fltVar = (playerNum == 1) ? "flt1" : "flt2";
        const char* baseVar = (playerNum == 1) ? "mp_base1" : "mp_base2";
        const char* pilotsVar = (playerNum == 1) ? "mp_pilots1" : "mp_pilots2";
        const int localHostFlag = (playerNum == 1) ? 1 : 0;

        float bx = 0.0f, bz = 0.0f, dirX = 0.0f, dirZ = 1.0f;
        if (isCoop) {
            bx = (playerNum == 1) ? -75.0f : 75.0f;
            bz = 0.0f;
            dirX = 0.0f;
            dirZ = 1.0f;
        } else {
            bx = (playerNum == 1) ? -215.0f : 215.0f;
            bz = 0.0f;
            dirX = (playerNum == 1) ? 1.0f : -1.0f;
            dirZ = 0.0f;
        }

        const BaseVariantSpec& baseHull = GetBaseVariantSpecSafe(cfg.base.hullVariant);
        const PilotSpec& basePilot = GetBasePilotSpecSafe(cfg.base.pilotIdx);
        const char* basePilotXml = ResolvePilotVariantXmlName(basePilot.xmlName, cfg.base.pilotVariant);
        if (std::strcmp(basePilotXml, "BasePilot") == 0 && baseHull.basePilotXml && baseHull.basePilotXml[0]) {
            basePilotXml = baseHull.basePilotXml;
        }
        char baseTagBuf[32] = {};
        std::snprintf(baseTagBuf, sizeof(baseTagBuf), "MP_%u", baseNetId);
        FleetTransfer::RegisterRuntimeHullTemplate(baseTagBuf, baseHull.xmlName);
        char block[1024] = {};
        std::snprintf(
            block, sizeof(block),
            "do\n"
            "  local s = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(%.1f, 0, %.1f))\n"
            "  if s then\n"
            "    s:SetName(\"MP_%u\")\n"
            "    local pl = CreatePilot(\"%s\")\n"
            "    if pl then %s[\"%s\"] = pl; s:AssignPilot(pl) end\n",
            baseHull.xmlName,
            bx, bz, dirX, dirZ,
            baseNetId,
            basePilotXml, pilotsVar, basePilotXml);
        lua += block;

        for (size_t t = 0; t < kMaxBaseTurrets; ++t) {
            appendModuleLine(GetTurretSpecSafe(cfg.base.turrets[t]).xmlName);
        }
        for (size_t s = 0; s < kMaxBaseSystems; ++s) {
            appendModuleLine(GetBaseSystemSpecSafe(cfg.base.systems[s]).xmlName);
        }

        const bool isLocalPlayer = (isHost && playerNum == 1) || (!isHost && playerNum == 2);
        if (isLocalPlayer) {
            std::snprintf(
                block, sizeof(block),
                "    local bf = %s:CreateFlight(PLAYER_MOTHERSHIP)\n"
                "    bf:AddShip(s)\n"
                "    %s = s\n"
                "    mp_ship_count = mp_ship_count + 1\n"
                "    mp_ships[mp_ship_count] = s\n"
                "    if isHost == %d and not focusShip then focusShip = s end\n"
                "  end\n"
                "end\n",
                grpVar,
                baseVar,
                localHostFlag);
        } else {
            std::snprintf(
                block, sizeof(block),
                "    local bf = %s:CreateFlight(\"MP_P%d_BASE_%u\")\n"
                "    bf:AddShip(s)\n"
                "    %s = s\n"
                "    mp_ship_count = mp_ship_count + 1\n"
                "    mp_ships[mp_ship_count] = s\n"
                "%s"
                "    if isHost == %d and not focusShip then focusShip = s end\n"
                "  end\n"
                "end\n",
                grpVar, playerNum, arenaSeq,
                baseVar,
                isCoop ? "    local r = pGrp:CreateShipAttachedRadar(s)\n"
                         "    if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end\n"
                       : "",
                localHostFlag);
        }
        lua += block;

        // Create fighter flights AFTER Mothership/Base so PLAYER_MOTHERSHIP gets hotkey '`' (index 0)
        // and fighter flights get hotkeys '1'/'2' (max 3 per flight to stay within FlightAIControl's 4-slot limit).
        const size_t activePilotCount = CountActivePilots(cfg);
        if (activePilotCount > 0) {
            std::snprintf(
                block, sizeof(block),
                "%s = %s:CreateFlight(\"MP_P%d_%u\")\n",
                fltVar, grpVar, playerNum, arenaSeq);
            lua += block;
        }
        if (activePilotCount > 3) {
            std::snprintf(
                block, sizeof(block),
                "%sB = %s:CreateFlight(\"MP_P%dB_%u\")\n",
                fltVar, grpVar, playerNum, arenaSeq);
            lua += block;
        }

        // Spawn configured pilots (up to 6)
        size_t activeIndex = 0;
        for (size_t i = 0; i < kMaxPilotSlots; ++i) {
            const PilotSlotLoadout& ps = cfg.pilots[i];
            if (!ps.active) continue;

            const HullSpec& hull = GetHullSpecSafe(ps.hullIdx);
            const char* hullSkinXml = ResolveHullSkinXmlName(ps.hullIdx, ps.skinIdx);
            const PilotSpec& pilot = GetFighterPilotSpecSafe(ps.pilotIdx);
            const char* pilotXml = ResolvePilotVariantXmlName(pilot.xmlName, ps.pilotVariant);
            const unsigned netId = baseNetId + 1u + static_cast<unsigned>(i);

            float fx = 0.0f, fz = 0.0f;
            if (isCoop) {
                const int row = static_cast<int>(activeIndex / 3u);
                const int col = static_cast<int>(activeIndex % 3u) - 1;
                fx = bx + static_cast<float>(col) * 24.0f;
                fz = 45.0f + static_cast<float>(row) * 24.0f;
            } else {
                const int col = static_cast<int>(activeIndex / 3u);
                const int row = static_cast<int>(activeIndex % 3u) - 1;
                const float xDist = 160.0f - static_cast<float>(col) * 26.0f;
                fx = (playerNum == 1) ? -xDist : xDist;
                fz = static_cast<float>(row) * 28.0f;
            }
            const bool secondFlight = (activeIndex >= 3u);
            ++activeIndex;

            char fighterTagBuf[32] = {};
            std::snprintf(fighterTagBuf, sizeof(fighterTagBuf), "MP_%u", netId);
            FleetTransfer::RegisterRuntimeHullTemplate(fighterTagBuf, hullSkinXml);
            std::snprintf(
                block, sizeof(block),
                "do\n"
                "  local s = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(%.1f, 0, %.1f))\n"
                "  if s then\n"
                "    s:SetName(\"MP_%u\")\n"
                "    local pl = CreatePilot(\"%s\")\n"
                "    if pl then %s[\"%s\"] = pl; s:AssignPilot(pl) end\n",
                hullSkinXml, fx, fz, dirX, dirZ,
                netId,
                pilotXml, pilotsVar, pilotXml);
            lua += block;

            for (uint8_t k = 0; k < hull.bigGuns && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetBigGunSpecSafe(ps.bigGuns[k]).xmlName);
            }
            for (uint8_t k = 0; k < hull.smallGuns && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetSmallGunSpecSafe(ps.smallGuns[k]).xmlName);
            }
            for (uint8_t k = 0; k < hull.rockets && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetRocketSpecSafe(ps.rockets[k]).xmlName);
            }
            for (uint8_t k = 0; k < hull.systems && k < kMaxFighterSlots; ++k) {
                appendModuleLine(GetFighterSystemSpecSafe(ps.systems[k]).xmlName);
            }

            const std::string targetFltVar = secondFlight ? (std::string(fltVar) + "B") : std::string(fltVar);
            std::snprintf(
                block, sizeof(block),
                "    %s:AddShip(s)\n"
                "    mp_ship_count = mp_ship_count + 1\n"
                "    mp_ships[mp_ship_count] = s\n"
                "%s"
                "    if isHost == %d and not focusShip then focusShip = s end\n"
                "  end\n"
                "end\n",
                targetFltVar.c_str(),
                (isCoop && !isLocalPlayer)
                    ? "    local r = pGrp:CreateShipAttachedRadar(s)\n"
                      "    if r then mp_ally_radar_count = mp_ally_radar_count + 1; mp_ally_radars[mp_ally_radar_count] = r end\n"
                    : "",
                localHostFlag);
            lua += block;
        }
    };

    emitPlayerFleet(1, p1);
    emitPlayerFleet(2, p2);

    lua += "if flt1  then flt1:SetFormation(\"shipFormation\") end\n";
    lua += "if flt1B then flt1B:SetFormation(\"shipFormation\") end\n";
    lua += "if flt2  then flt2:SetFormation(\"shipFormation\") end\n";
    lua += "if flt2B then flt2B:SetFormation(\"shipFormation\") end\n";
    lua += isCoop
        ? "if focusShip then FocusOn(focusShip, Vector3(0, 0.4, -1)) end\n"
        : "if focusShip then FocusOn(focusShip, Vector3(0, 0.35, -1)) end\n";

    g_coopRadarSharingActive.store(isCoop);
    if (isCoop) {
        g_coopRadarScanLogged.store(false);
    }
    g_applyingRemoteDeath = true;
    g_applyingRemoteFlight = true;
    const bool ok = RunLuaString(lua.c_str());
    g_applyingRemoteFlight = false;
    g_applyingRemoteDeath = false;
    if (ok) {
        MP_LOG_INFO("[HANGAR] Spawned %s #%u (P1: %u pilots, P2: %u pilots%s)",
                    isCoop ? "CO-OP Custom Match" : "1v1 Custom Match",
                    arenaSeq,
                    static_cast<unsigned>(CountActivePilots(p1)),
                    static_cast<unsigned>(CountActivePilots(p2)),
                    isCoop ? ", shared ally radars attached" : "");
    }
    return ok;
}

bool MpHooks::SpawnCoopPirateWave(uint32_t arenaSeq, uint32_t waveNum, bool isHost, const float center[3]) {
    struct PirateSpec {
        const char* hull;
        const char* pilot;
        float       xOff;
        float       zOff;
        float       dirX;
        float       dirZ;
        uint8_t     flank;     // 0 = A (attacks Base1), 1 = B (attacks Base2)
        bool        ownFlight;
        const char* mod0;
        const char* mod1;
        const char* mod2;
        const char* mod3;
        const char* mapLabel;
        const char* mapIcon;
    };

    // Fala 1 (NetID 3101..3108): Zwiad i Awangarda z Bramy Północnej
    static constexpr PirateSpec kWave1[] = {
        { "Excalibur_pir1",  "PirateCaptain", -95.0f,  465.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Naginata_pir1",   "PirateTough",   -70.0f,  480.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Naginata_pir2",   "PirateTough",   -45.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hammerhead_pir2", "PirateTough",  -120.0f,  485.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Excalibur_pir1",  "PirateCaptain",  95.0f,  465.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Stormcrow_pir1",  "PirateTough",    70.0f,  480.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hammerhead_pir2", "PirateTough",    45.0f,  495.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Yari_pir2",       "PirateTough",   120.0f,  485.0f, -0.2f, -1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 2 (NetID 3201..3210): Korwety Uderzeniowe z obu bram (atak kleszczowy)
    static constexpr PirateSpec kWave2[] = {
        { "Butcher_pir1",  "PirateCaptain",  -80.0f,  465.0f,  0.15f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher",  "nav_target.dds" },
        { "Tiger_pir1",    "PirateCaptain", -115.0f,  485.0f,  0.20f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cleaner_pir1",  "PirateTough",    -50.0f,  495.0f,  0.15f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir2",   "PirateTough",   -140.0f,  500.0f,  0.25f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Raptor_pir1",   "PirateTough",    -85.0f,  515.0f,  0.15f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cavalier_pat1", "PirateCaptain",   80.0f, -465.0f, -0.15f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Cavalier", "nav_target.dds" },
        { "Tiger_pir1",    "PirateCaptain",  115.0f, -485.0f, -0.20f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cleaner_pir1",  "PirateTough",     50.0f, -495.0f, -0.15f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir2",   "PirateTough",    140.0f, -500.0f, -0.25f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "EvilEye_pir1",  "PirateTough",     85.0f, -515.0f, -0.15f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 3 (NetID 3301..3312): Dwa pirackie Statki-Bazy + ciężka eskorta
    static constexpr PirateSpec kWave3[] = {
        { "Mothership_pirate_old", "PirateAdmiral",  -65.0f,  455.0f,  0.1f, -1.0f, 0, true, "Turret_BG4", "Turret_BG4", "Turret_BG5", "Turret_BG5", "Piracki Statek-Baza",      "nav_arba_pir.dds" },
        { "Gunslinger_pir1",       "PirateCaptain", -120.0f,  475.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    -20.0f,  485.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Tiger_pir1",            "PirateTough",   -150.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",    -90.0f,  505.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "EvilEye_pir1",          "PirateTough",    -50.0f,  515.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Mothership_pirate",     "PirateCaptain",   65.0f, -455.0f, -0.1f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Piracki Statek-Baza Arba", "nav_arba_pir.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",  120.0f, -475.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",     20.0f, -485.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Cleaner_pir1",          "PirateTough",    150.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir2",           "PirateTough",     90.0f, -505.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Raptor_pir1",           "PirateTough",     50.0f, -515.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 4 (NetID 3401..3412): Krążownik Stone Arrow + Statek-Baza + 2 korwety + elita
    static constexpr PirateSpec kWave4[] = {
        { "StoneArrow1",           "PirateAdmiral",  -60.0f,  450.0f,  0.1f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Krążownik Stone Arrow", "nav_stone_arr.dds" },
        { "Butcher_pir1",          "PirateCaptain", -125.0f,  465.0f,  0.2f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher",       "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",  -20.0f,  485.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    -95.0f,  500.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",   -155.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Tiger_pir1",            "PirateTough",    -55.0f,  515.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Mothership_pirate_old", "PirateCaptain",   60.0f, -450.0f, -0.1f,  1.0f, 1, true, "Turret_BG4", "Turret_BG5", "Turret_BG8", "Turret_BG8", "Piracki Statek-Baza", "nav_arba_pir.dds" },
        { "Butcher_pir1",          "PirateCaptain",  125.0f, -465.0f, -0.2f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher",       "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",   20.0f, -485.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",     95.0f, -500.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",    155.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "EvilEye_pir1",          "PirateTough",     55.0f, -515.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    // Fala 5 (NetID 3501..3515): FINAŁ — Wielka Armada Krwawego Syndykatu
    static constexpr PirateSpec kWave5[] = {
        { "Super_Chimera1",        "PirateAdmiral",  -45.0f,  445.0f,  0.1f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "FLAGOWIEC: Super Chimera", "nav_chimera_pir.dds" },
        { "Mothership_pirate_old", "PirateCaptain", -125.0f,  465.0f,  0.2f, -1.0f, 0, true, "Turret_BG8", "Turret_BG8", "Turret_BG8", "Turret_BG8", "Piracki Statek-Baza", "nav_arba_pir.dds" },
        { "Butcher_viper1",        "PirateCaptain",   25.0f,  470.0f,  0.0f, -1.0f, 0, true,  nullptr, nullptr, nullptr, nullptr, "Elitarna Korweta Gwardii", "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",  -90.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Gunslinger_pir1",       "PirateTough",   -160.0f,  495.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    -45.0f,  510.0f,  0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",     45.0f,  510.0f, -0.1f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",   -115.0f,  520.0f,  0.2f, -1.0f, 0, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Mothership_pirate_old", "PirateAdmiral",   55.0f, -450.0f, -0.1f,  1.0f, 1, true, "Turret_BG4", "Turret_BG8", "Turret_BG8", "Turret_BG10", "Piracki Statek-Baza", "nav_arba_pir.dds" },
        { "Butcher_pir1",          "PirateCaptain",  130.0f, -465.0f, -0.2f,  1.0f, 1, true,  nullptr, nullptr, nullptr, nullptr, "Korweta Butcher", "nav_target.dds" },
        { "Gunslinger_pir1",       "PirateCaptain",   20.0f, -490.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Gunslinger_pir1",       "PirateTough",     95.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Hrimturs_pir1",         "PirateTough",    160.0f, -495.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Tiger_pir1",            "PirateTough",     50.0f, -515.0f, -0.1f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
        { "Bident_pir3",           "PirateTough",    115.0f, -520.0f, -0.2f,  1.0f, 1, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
    };

    const PirateSpec* specs = kWave1;
    size_t count = sizeof(kWave1) / sizeof(kWave1[0]);
    uint32_t netBase = 3101u;
    if (waveNum == 2u) {
        specs = kWave2;
        count = sizeof(kWave2) / sizeof(kWave2[0]);
        netBase = 3201u;
    } else if (waveNum == 3u) {
        specs = kWave3;
        count = sizeof(kWave3) / sizeof(kWave3[0]);
        netBase = 3301u;
    } else if (waveNum == 4u) {
        specs = kWave4;
        count = sizeof(kWave4) / sizeof(kWave4[0]);
        netBase = 3401u;
    } else if (waveNum >= 5u) {
        specs = kWave5;
        count = sizeof(kWave5) / sizeof(kWave5[0]);
        netBase = 3501u;
    }

    std::string lua;
    lua.reserve(8192);
    char hdrBuf[768] = {};
    std::snprintf(
        hdrBuf, sizeof(hdrBuf),
        "local cx, cy, cz = %.1f, %.1f, %.1f\n"
        "local eGrp = mp_enemy_grp\n"
        "if not eGrp then\n"
        "  local eTeam = CreateTeam(\"MP_Enemy_Team\")\n"
        "  eGrp = eTeam:CreateGroup(\"MP_Enemy_Group\")\n"
        "  mp_enemy_grp = eGrp\n"
        "end\n"
        "if not mp_ships then mp_ships = {}; mp_ship_count = 0 end\n"
        "if MP_ClearBossNavs then MP_ClearBossNavs() end\n"
        "if CreatePortalGlow then\n"
        "  CreatePortalGlow(Vector3(cx, cy, cz + 540.0), Vector3(0, 0, -1), 6)\n"
        "%s"
        "end\n"
        "local fltA = eGrp:CreateFlight(\"MP_PIR_W%uA_%u\")\n"
        "local fltB = eGrp:CreateFlight(\"MP_PIR_W%uB_%u\")\n",
        center[0], center[1], center[2],
        (waveNum >= 2u)
            ? "  CreatePortalGlow(Vector3(cx, cy, cz - 540.0), Vector3(0, 0, 1), 6)\n"
            : "",
        waveNum, arenaSeq,
        waveNum, arenaSeq);
    lua += hdrBuf;

    for (size_t i = 0; i < count; ++i) {
        const PirateSpec& sp = specs[i];
        const unsigned netId = static_cast<unsigned>(netBase + i);

        std::string modLines;
        const char* mods[4] = { sp.mod0, sp.mod1, sp.mod2, sp.mod3 };
        for (const char* m : mods) {
            if (m && m[0]) {
                char mBuf[96] = {};
                std::snprintf(mBuf, sizeof(mBuf), "    p:AddModule(\"%s\")\n", m);
                modLines += mBuf;
            }
        }

        char navLine[256] = {};
        if (sp.mapLabel && sp.mapIcon) {
            std::snprintf(
                navLine, sizeof(navLine),
                "    if MP_AddBossNav then MP_AddBossNav(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), \"%s\", p) end\n",
                sp.mapLabel, sp.xOff, sp.zOff, sp.mapIcon);
        }

        char fltLine[256] = {};
        if (sp.ownFlight) {
            std::snprintf(
                fltLine, sizeof(fltLine),
                "  local bFlt = eGrp:CreateFlight(\"MP_PIR_BOSS_%u_%u\")\n"
                "  bFlt:AddShip(p)\n"
                "%s",
                waveNum, netId,
                isHost
                    ? (sp.flank == 0
                        ? "  if mp_base1 and mp_base1:IsAlive() then bFlt:Attack(mp_base1) elseif mp_base2 and mp_base2:IsAlive() then bFlt:Attack(mp_base2) end\n"
                        : "  if mp_base2 and mp_base2:IsAlive() then bFlt:Attack(mp_base2) elseif mp_base1 and mp_base1:IsAlive() then bFlt:Attack(mp_base1) end\n")
                    : "");
        } else {
            std::snprintf(fltLine, sizeof(fltLine),
                          sp.flank == 0 ? "  fltA:AddShip(p)\n" : "  fltB:AddShip(p)\n");
        }

        char lineBuf[1280] = {};
        std::snprintf(
            lineBuf, sizeof(lineBuf),
            "do\n"
            "  local p = CreateCarcass(\"%s\", Vector3(cx + (%.1f), cy, cz + (%.1f)), Vector3(%.2f, 0, %.2f))\n"
            "  if p then\n"
            "    p:SetName(\"MP_%u\")\n"
            "    local pl = CreatePilot(\"%s\")\n"
            "    if pl then p:AssignPilot(pl) end\n"
            "%s"
            "%s"
            "    if p.PlayFX then p:PlayFX(\"Portal Out.shfx\") end\n"
            "%s"
            "    mp_ship_count = mp_ship_count + 1\n"
            "    mp_ships[mp_ship_count] = p\n"
            "  end\n"
            "end\n",
            sp.hull, sp.xOff, sp.zOff, sp.dirX, sp.dirZ,
            netId,
            sp.pilot,
            modLines.c_str(),
            navLine,
            fltLine);
        lua += lineBuf;
    }

    lua += "fltA:SetFormation(\"shipFormation\")\n";
    lua += "fltB:SetFormation(\"shipFormation\")\n";
    if (isHost) {
        lua += "if mp_base1 and mp_base1:IsAlive() then fltA:Attack(mp_base1) elseif mp_base2 and mp_base2:IsAlive() then fltA:Attack(mp_base2) end\n";
        lua += "if mp_base2 and mp_base2:IsAlive() then fltB:Attack(mp_base2) elseif mp_base1 and mp_base1:IsAlive() then fltB:Attack(mp_base1) end\n";
    }

    const std::string luaCp1250 = Utf8ToCp1250(lua);
    g_applyingRemoteFlight = true;
    const bool ok = RunLuaString(luaCp1250.c_str());
    g_applyingRemoteFlight = false;
    if (ok) {
        MP_LOG_INFO("[CO-OP] Spawned Pirate Wave %u/5 (%zu ships)", waveNum, count);
    }
    return ok;
}

bool MpHooks::TriggerCoopScenarioEvent(CoopScenarioEvent evt, uint32_t waveNum, uint8_t lostBaseMask) {
    std::string luaUtf8;
    luaUtf8.reserve(2048);

    auto appendQuest = [&luaUtf8](const char* qId, const char* title, const char* desc, const char* state) {
        char buf[512] = {};
        std::snprintf(buf, sizeof(buf),
                      "if AddQuest then AddQuest(\"%s\", \"%s\", \"%s\", %s) end\n",
                      qId, title, desc, state);
        luaUtf8 += buf;
    };
    auto setQuest = [&luaUtf8](const char* qId, const char* state) {
        char buf[160] = {};
        std::snprintf(buf, sizeof(buf),
                      "if SetQuestState then SetQuestState(\"%s\", %s) end\n",
                      qId, state);
        luaUtf8 += buf;
    };

    switch (evt) {
    case CoopScenarioEvent::IntroBriefing:
        appendQuest("mp_q_main",
                    "Obrona Sektora Korynt",
                    "Utrzymaj oba Statki-Bazy i rozbij nadciągającą Armadę Krwawego Syndykatu.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_base,  \": Wyjście z nadprzestrzeni udane. Oba Statki-Bazy na pozycji w Sektorze Korynt.\", 6 },\n"
            "    { mp_dlg_hero,  \": Bramy Północna i Południowa właśnie się rozjarzyły. Krwawy Syndykat szykuje tu pełną inwazję.\", 6 },\n"
            "    { mp_dlg_astra, \": Formować skrzydła przy bazach! Jeśli stracimy choć jeden Statek-Bazę, cały sektor padnie.\", 6 },\n"
            "    { mp_dlg_base,  \": Stacja Handlowa Bastion-7 na południowym zachodzie przyjmuje dokowanie Statków-Baz na dozbrojenie i zakupy.\", 7 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave1Start:
        appendQuest("mp_q_w1",
                    "Fala 1/5: Awangarda Piratów",
                    "Zniszcz zwiad i pierwszą falę myśliwców wychodzących z Bramy Północnej.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_pirate, \": Patrzcie na te dwa wypasione frachtowce! Rozszarpać ich eskortę i brać łupy!\", 6 },\n"
            "    { mp_dlg_ace,    \": Zaledwie rozgrzewka, wilki! Pierwsza eskadra myśliwców idzie od północy - zdjąć ich!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave2Start:
        setQuest("mp_q_w1", "QUEST_DONE");
        appendQuest("mp_q_w2",
                    "Fala 2/5: Korwety Syndykatu",
                    "Odeprzyj atak kleszczowy z obu bram i zniszcz wrogie korwety.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_corsair, \": Uwaga na skanery! Piraci otworzyli obie bramy naraz - wychodzą ciężkie korwety Butcher i Cavalier!\", 6 },\n"
            "    { mp_dlg_viper,   \": Chcą nas wziąć w kleszcze między Posterunkiem a Kopalnią. Rozbić ich osłonę!\", 6 },\n"
            "    { mp_dlg_hero,    \": Skupić ogień rakietowy na korwetach i pilnować skrzydeł baz!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave3Start:
        setQuest("mp_q_w2", "QUEST_DONE");
        appendQuest("mp_q_w3",
                    "Fala 3/5: Statki-Bazy Łupieżców",
                    "Zniszcz dwa pirackie Statki-Bazy oraz ich ciężką eskortę.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_admiral, \": Tu Flagowy Krwawego Syndykatu! Dwa nasze Statki-Bazy już w sektorze - poddajcie się albo płońcie!\", 7 },\n"
            "    { mp_dlg_phantom, \": Masywne sygnatury po obu stronach mapy... Idą pełne bazy piratów z ciężką osłoną!\", 6 },\n"
            "    { mp_dlg_ace,     \": Świetnie, im większy cel, tym trudniej spudłować. Rozbroić ich wieżyczki i przebić kadłuby!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave4Start:
        setQuest("mp_q_w3", "QUEST_DONE");
        appendQuest("mp_q_w4",
                    "Fala 4/5: Krążownik i Flota Szturmowa",
                    "Zlikwiduj uprowadzony krążownik Stone Arrow, Statek-Bazę i korwety.",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_astra,   \": Odczyt klasy ciężkiego krążownika! Zdobyczny Stone Arrow wspierany przez bazę i dwie korwety!\", 7 },\n"
            "    { mp_dlg_corsair, \": Pancerz 4000 jednostek i ciężka artyleria! Uważajcie na krzyżowy ogień wieżyczek!\", 6 },\n"
            "    { mp_dlg_hero,    \": Przełamujemy jedną flankę naraz - utrzymajcie naprawy i osłony na bazach!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Wave5Start:
        setQuest("mp_q_w4", "QUEST_DONE");
        appendQuest("mp_q_w5",
                    "Fala 5/5: Wielka Armada Syndykatu",
                    "Zniszcz flagową Super Chimerę, oba pirackie Statki-Bazy i gwardię Admirała!",
                    "QUEST_PROCESS");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_admiral, \": Dość tej farsy! Cała Wielka Armada wchodzi do boju - Super Chimera i dwie Bazy Uderzeniowe!\", 7 },\n"
            "    { mp_dlg_viper,   \": Niebo aż kipi od sygnałów! Super Chimera, dwa pirackie Statki-Bazy i elitarna gwardia!\", 6 },\n"
            "    { mp_dlg_base,    \": Wszystkie systemy obronne na maksimum. Cała moc do wieżyczek i hangarów!\", 6 },\n"
            "    { mp_dlg_hero,    \": Ostatnie natarcie, Wilki! Dla Sektora Korynt - rozbić Armadę do ostatniego statku!\", 6 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::WaveCleared: {
        luaUtf8 += "if MP_ClearBossNavs then MP_ClearBossNavs() end\n";
        if (waveNum >= 1u && waveNum <= 5u) {
            char qName[32] = {};
            std::snprintf(qName, sizeof(qName), "mp_q_w%u", waveNum);
            setQuest(qName, "QUEST_DONE");
        }
        char msgBuf[512] = {};
        std::snprintf(
            msgBuf, sizeof(msgBuf),
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_astra, \": Fala %u/5 odparta! (+25 000 Kr budżetu). Macie 10 sekund na zebranie kontenerów i regenerację osłon!\", 7 },\n"
            "  })\n"
            "end\n",
            waveNum);
        luaUtf8 += msgBuf;
        break;
    }

    case CoopScenarioEvent::Victory:
        luaUtf8 += "if MP_ClearBossNavs then MP_ClearBossNavs() end\n";
        setQuest("mp_q_w5", "QUEST_DONE");
        setQuest("mp_q_main", "QUEST_DONE");
        luaUtf8 +=
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_astra, \": Super Chimera i ostatnie Statki-Bazy Syndykatu zniszczone! Czyste niebo w całym sektorze!\", 7 },\n"
            "    { mp_dlg_ace,   \": Niezły wynik jak na dwa zespoły najemników. Tego długo nie zapomną na Rubieżach!\", 6 },\n"
            "    { mp_dlg_hero,  \": Świetna robota, partnerze. Sektor Korynt bezpieczny (+75 000 Kr premii). Wracamy do hangaru!\", 7 },\n"
            "  })\n"
            "end\n";
        break;

    case CoopScenarioEvent::Defeat: {
        luaUtf8 += "if MP_ClearBossNavs then MP_ClearBossNavs() end\n";
        setQuest("mp_q_main", "QUEST_FAILED");
        if (lostBaseMask == 1u) {
            luaUtf8 += "if FocusOn and mp_base1 then FocusOn(mp_base1) end\n";
        } else if (lostBaseMask == 2u) {
            luaUtf8 += "if FocusOn and mp_base2 then FocusOn(mp_base2) end\n";
        } else {
            luaUtf8 += "if FocusOn then if mp_base1 then FocusOn(mp_base1) elseif mp_base2 then FocusOn(mp_base2) end end\n";
        }
        const char* alarmMsg =
            (lostBaseMask == 3u)
                ? ": ALARM: Oba Statki-Bazy zniszczone! Floty straciły bazy operacyjne..."
                : (lostBaseMask == 1u
                    ? ": ALARM: Statek-Baza Gracza 1 został zniszczony! Misja obrony załamana..."
                    : ": ALARM: Statek-Baza Gracza 2 został zniszczony! Misja obrony załamana...");
        char defeatBuf[768] = {};
        std::snprintf(
            defeatBuf, sizeof(defeatBuf),
            "if MP_PlayDialog then\n"
            "  MP_PlayDialog({\n"
            "    { mp_dlg_base,    \"%s\", 5 },\n"
            "    { mp_dlg_admiral, \": Sektor Korynt należy teraz do Krwawego Syndykatu! Zbierajcie resztki ich flot!\", 6 },\n"
            "  })\n"
            "end\n",
            alarmMsg);
        luaUtf8 += defeatBuf;
        break;
    }
    }

    if (luaUtf8.empty()) return true;
    const std::string luaCp1250 = Utf8ToCp1250(luaUtf8);
    const bool ok = RunLuaString(luaCp1250.c_str());
    if (ok) {
        MP_LOG_INFO("[SCENARIO] Triggered event %u (wave %u, lostMask=%u)",
                    static_cast<unsigned>(evt), waveNum, static_cast<unsigned>(lostBaseMask));
    }
    return ok;
}

bool MpHooks::ShowMatchEndDialog(uint8_t outcome, uint8_t lostBaseMask, uint32_t waveNum, uint32_t maxWaves,
                                 int32_t creditsEarned, bool isCoop, bool isDraw) {
    g_matchEndDialogShown.store(true, std::memory_order_release);

    char titleBuf[128] = {};
    char bodyBuf[512] = {};
    if (isCoop) {
        if (outcome == 2u) {
            std::snprintf(titleBuf, sizeof(titleBuf), "PORAŻKA - MISJA NIEUDANA");
            const char* who =
                (lostBaseMask == 3u)
                    ? "Oba Statki-Bazy zostały zniszczone"
                    : (lostBaseMask == 1u
                        ? "Statek-Baza Gracza 1 został zniszczony"
                        : "Statek-Baza Gracza 2 został zniszczony");
            std::snprintf(
                bodyBuf, sizeof(bodyBuf),
                "%s na Fali %u/%u!|"
                "Obrona Sektora Korynt załamała się - misja zakończona niepowodzeniem.|"
                "Kliknij OK, aby zakończyć misję i wrócić do lobby.",
                who, waveNum, maxWaves);
        } else {
            std::snprintf(titleBuf, sizeof(titleBuf), "ZWYCIĘSTWO - SEKTOR KORYNT OBRONIONY!");
            std::snprintf(
                bodyBuf, sizeof(bodyBuf),
                "Wszystkie %u fal Armady Krwawego Syndykatu zostało rozbitych!|"
                "Zdobyte kredyty w tej misji: +%d Kr.|"
                "Kliknij OK, aby zakończyć misję i wrócić do lobby.",
                maxWaves, creditsEarned);
        }
    } else {
        if (isDraw) {
            std::snprintf(titleBuf, sizeof(titleBuf), "REMIS - KONIEC STARCIA 1v1");
        } else if (outcome == 1u) {
            std::snprintf(titleBuf, sizeof(titleBuf), "ZWYCIĘSTWO - STARCIE 1v1");
        } else {
            std::snprintf(titleBuf, sizeof(titleBuf), "PORAŻKA - STARCIE 1v1");
        }
        std::snprintf(
            bodyBuf, sizeof(bodyBuf),
            "Starcie 1v1 zakończone! Zdobyte kredyty: +%d Kr.|"
            "Kliknij OK, aby zakończyć misję i wrócić do lobby.",
            creditsEarned);
    }

    char luaBuf[768] = {};
    std::snprintf(
        luaBuf, sizeof(luaBuf),
        "if ShowMsgBox then\n"
        "  ShowMsgBox(\"%s\", \"%s\", MP_OnMatchEndOK)\n"
        "elseif Exit then\n"
        "  Exit()\n"
        "end\n",
        titleBuf, bodyBuf);

    const std::string luaCp1250 = Utf8ToCp1250(luaBuf);
    const bool ok = RunLuaString(luaCp1250.c_str());
    MP_LOG_INFO("[MATCH] ShowMatchEndDialog outcome=%u lostMask=%u wave=%u/%u credits=%d -> ok=%d",
                static_cast<unsigned>(outcome), static_cast<unsigned>(lostBaseMask),
                waveNum, maxWaves, creditsEarned, ok ? 1 : 0);
    return ok;
}

void MpHooks::ResetMatchEndDialogFlag() {
    g_matchEndDialogShown.store(false, std::memory_order_release);
}

bool MpHooks::LoadEmptyArenaLevel() {
    EnsureEmptyArenaLevelFiles();
    void* wm = ResolveWorldManager();
    if (!wm || !g_origSetState) {
        MP_LOG_ERROR("[BOOT] LoadEmptyArenaLevel: WorldManager not ready");
        return false;
    }

    const char* levelName = "mp_arena";
    if (VfsFileExistsSEH("DATA\\Scripts\\mp_arena\\level.lst")) {
        g_emptyArenaMapLoaded.store(true, std::memory_order_release);
    } else {
        MP_LOG_ERROR("[BOOT] DATA\\Scripts\\mp_arena\\level.lst not visible in VFS; falling back to level_0_01");
        levelName = "level_0_01";
        g_emptyArenaMapLoaded.store(false, std::memory_order_release);
    }

    if (!StartLevelAndEnterGameSEH(wm, levelName)) {
        MP_LOG_ERROR("[BOOT] StartLevelAndEnterGameSEH('%s') failed", levelName);
        return false;
    }

    g_arenaLoadStartedMs.store(GetTickCount64(), std::memory_order_release);
    MP_LOG_INFO("[BOOT] Loaded arena map '%s' (skipped intro & menu)", levelName);
    return true;
}

bool MpHooks::IsEmptyArenaMapLoaded() {
    return g_emptyArenaMapLoaded.load(std::memory_order_acquire);
}

bool MpHooks::ArenaMapExpected() {
    return g_emptyArenaMapLoaded.load(std::memory_order_acquire) || !g_autoBootEnabled;
}

bool MpHooks::MenuLaunchSpawnGate() {
    if (g_autoBootEnabled) return true; // launcher flow: arena already loaded at boot
    if (!g_emptyArenaMapLoaded.load(std::memory_order_acquire)) {
        if (!g_pendingAutoLoadArena) {
            MP_LOG_INFO("[BOOT] Menu launch: loading mp_arena before spawn");
            g_pendingAutoLoadArena = true;
            g_autoLoadWaitTicks = 0;
        }
        return false;
    }
    return IsArenaReadyForSpawn();
}

bool MpHooks::IsArenaReadyForSpawn() {
    if (!g_emptyArenaMapLoaded.load(std::memory_order_acquire)) return false;
    if (GetCurrentPauseMode() < 0) return false;
    if (!IsLuaStateAliveSEH()) return false;
    const ULONGLONG loadedAt = g_arenaLoadStartedMs.load(std::memory_order_acquire);
    return (loadedAt != 0) && ((GetTickCount64() - loadedAt) >= 1200u);
}

} // namespace swmp
