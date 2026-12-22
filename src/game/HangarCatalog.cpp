#include "HangarCatalog.h"

#include <algorithm>
#include <cstring>

namespace swmp {

namespace {

constexpr BaseVariantSpec kBaseVariants[kMaxBaseVariants] = {
    { "Mothership",         "Star Wolf",            "base.variant_wolf",    "pl",  "BasePilot" },
    { "Mothership_heretic", "Star Wolf (Heretic)",  "base.variant_heretic", "",    "MP_BasePilot_Heretic" },
    { "Mothership_tri",     "Star Wolf (Triada)",   "base.variant_tri",     "tri", "MP_BasePilot_Tri" },
    { "Mothership_pir",     "Star Wolf (Pirates)",  "base.variant_pir",     "pir", "MP_BasePilot_Pir" },
    { "Mothership_pat",     "Star Wolf (Patrol)",   "base.variant_pat",     "pat", "MP_BasePilot_Pat" },
    { "Mothership_nav",     "Star Wolf (Navy)",     "base.variant_nav",     "nav", "MP_BasePilot_Nav" },
    { "Mothership_ino",     "Star Wolf (INOCO)",    "base.variant_ino",     "ino", "MP_BasePilot_Ino" },
    { "Mothership_uss",     "Star Wolf (USS)",      "base.variant_uss",     "uss", "MP_BasePilot_Uss" },
    { "Mothership_lan",     "Star Wolf (Llanowar)", "base.variant_lan",     "lan", "MP_BasePilot_Lan" },
};

constexpr HullSpec kHulls[] = {
    { "Brigand_pl0",    "Brigand",        2500u,   40u,  20u, 1, 0, 0, 1 },
    { "Hatchet_pl0",    "Hatchet",        3000u,   70u,  30u, 0, 2, 0, 3 },
    { "Hammerhead_pl0", "Hammerhead",     4000u,  110u,  40u, 0, 2, 2, 1 },
    { "Yari_pl0",       "Yari",           5500u,   50u,  30u, 1, 0, 0, 1 },
    { "Naginata_pl0",   "Naginata",       6000u,   90u,  50u, 0, 2, 2, 1 },
    { "Excalibur_pl0",  "Excalibur",     15000u,   70u,  50u, 1, 0, 2, 2 },
    { "TieFly_pl0",     "Tie-Fly",       18000u,   80u, 100u, 0, 2, 1, 2 },
    { "Stormcrow_pl0",  "Stormcrow",     23000u,  100u, 120u, 1, 0, 1, 2 },
    { "Raptor_pl0",     "Raptor",        27000u,  130u, 130u, 0, 4, 0, 3 },
    { "Cleaner_pl0",    "Cleaner",       28000u,  250u, 110u, 2, 0, 0, 2 },
    { "Bident_pl0",     "Bident",        35000u,  200u, 140u, 0, 2, 4, 2 },
    { "Excalibur_wolf0","Excalibur Wolf",45000u,   70u,  90u, 1, 0, 2, 2 },
    { "EvilEye_pl0",    "Evil Eye",      45000u,  200u, 200u, 1, 0, 1, 3 },
    { "Tiger_pl0",      "Tiger",         70000u,  320u, 320u, 2, 0, 0, 3 },
    { "Trident_pl0",    "Trident",       90000u,  300u, 400u, 0, 3, 1, 4 },
    { "Hrimturs_pl0",   "Hrimturs",     105000u,  450u, 350u, 0, 1, 4, 2 },
    { "Wyvern_pl0",     "Wyvern",       200000u,  600u, 600u, 2, 0, 0, 2 },
    { "Gunslinger_pl0", "Gunslinger",   280000u,  430u, 450u, 3, 0, 0, 2 },
};

constexpr HullSkinSpec kSkinsBrigand[] = {
    { "Brigand_pl0",  "pl",  "Player" },
    { "Brigand_tri0", "tri", "Triada" },
    { "Brigand_pir0", "pir", "Pirates" },
    { "Brigand_pat0", "pat", "Patrol" },
    { "Brigand_ino0", "ino", "INOCO" },
    { "Brigand_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsHatchet[] = {
    { "Hatchet_pl0",  "pl",  "Player" },
    { "Hatchet_tri0", "tri", "Triada" },
    { "Hatchet_pir0", "pir", "Pirates" },
    { "Hatchet_pat0", "pat", "Patrol" },
    { "Hatchet_ino0", "ino", "INOCO" },
    { "Hatchet_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsHammerhead[] = {
    { "Hammerhead_pl0",  "pl",  "Player" },
    { "Hammerhead_tri0", "tri", "Triada" },
    { "Hammerhead_pir0", "pir", "Pirates" },
    { "Hammerhead_pat0", "pat", "Patrol" },
    { "Hammerhead_ino0", "ino", "INOCO" },
    { "Hammerhead_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsYari[] = {
    { "Yari_pl0",  "pl",  "Player" },
    { "Yari_tri0", "tri", "Triada" },
    { "Yari_pir0", "pir", "Pirates" },
    { "Yari_pat0", "pat", "Patrol" },
    { "Yari_ino0", "ino", "INOCO" },
    { "Yari_uss0", "uss", "USS" },
    { "Yari_lan0", "lan", "Llanowar" },
};
constexpr HullSkinSpec kSkinsNaginata[] = {
    { "Naginata_pl0",  "pl",  "Player" },
    { "Naginata_tri0", "tri", "Triada" },
    { "Naginata_pir0", "pir", "Pirates" },
    { "Naginata_pat0", "pat", "Patrol" },
    { "Naginata_ino0", "ino", "INOCO" },
    { "Naginata_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsExcalibur[] = {
    { "Excalibur_pl0",  "pl",  "Player" },
    { "Excalibur_tri0", "tri", "Triada" },
    { "Excalibur_pir0", "pir", "Pirates" },
    { "Excalibur_pat0", "pat", "Patrol" },
    { "Excalibur_ino0", "ino", "INOCO" },
    { "Excalibur_uss0", "uss", "USS" },
    { "Excalibur_lan0", "lan", "Llanowar" },
};
constexpr HullSkinSpec kSkinsTieFly[] = {
    { "TieFly_pl0",  "pl",  "Player" },
    { "TieFly_tri0", "tri", "Triada" },
    { "TieFly_pir0", "pir", "Pirates" },
    { "TieFly_pat0", "pat", "Patrol" },
    { "TieFly_nav0", "nav", "Navy" },
    { "TieFly_ino0", "ino", "INOCO" },
    { "TieFly_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsStormcrow[] = {
    { "Stormcrow_pl0",  "pl",  "Player" },
    { "Stormcrow_tri0", "tri", "Triada" },
    { "Stormcrow_pir0", "pir", "Pirates" },
    { "Stormcrow_pat0", "pat", "Patrol" },
    { "Stormcrow_nav0", "nav", "Navy" },
    { "Stormcrow_ino0", "ino", "INOCO" },
    { "Stormcrow_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsRaptor[] = {
    { "Raptor_pl0",  "pl",  "Player" },
    { "Raptor_tri0", "tri", "Triada" },
    { "Raptor_pir0", "pir", "Pirates" },
    { "Raptor_pat0", "pat", "Patrol" },
    { "Raptor_nav0", "nav", "Navy" },
    { "Raptor_ino0", "ino", "INOCO" },
    { "Raptor_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsCleaner[] = {
    { "Cleaner_pl0",  "pl",  "Player" },
    { "Cleaner_tri0", "tri", "Triada" },
    { "Cleaner_pir0", "pir", "Pirates" },
    { "Cleaner_pat0", "pat", "Patrol" },
    { "Cleaner_nav0", "nav", "Navy" },
    { "Cleaner_ino0", "ino", "INOCO" },
    { "Cleaner_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsBident[] = {
    { "Bident_pl0",  "pl",  "Player" },
    { "Bident_tri0", "tri", "Triada" },
    { "Bident_pir0", "pir", "Pirates" },
    { "Bident_pat0", "pat", "Patrol" },
    { "Bident_nav0", "nav", "Navy" },
    { "Bident_ino0", "ino", "INOCO" },
    { "Bident_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsExcaliburWolf[] = {
    { "Excalibur_wolf0", "pl", "Wolf" },
};
constexpr HullSkinSpec kSkinsEvilEye[] = {
    { "EvilEye_pl0",  "pl",  "Player" },
    { "EvilEye_tri0", "tri", "Triada" },
    { "EvilEye_pir0", "pir", "Pirates" },
    { "EvilEye_pat0", "pat", "Patrol" },
    { "EvilEye_ino0", "ino", "INOCO" },
    { "EvilEye_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsTiger[] = {
    { "Tiger_pl0",  "pl",  "Player" },
    { "Tiger_tri0", "tri", "Triada" },
    { "Tiger_pir0", "pir", "Pirates" },
    { "Tiger_pat0", "pat", "Patrol" },
    { "Tiger_nav0", "nav", "Navy" },
    { "Tiger_ino0", "ino", "INOCO" },
    { "Tiger_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsTrident[] = {
    { "Trident_pl0",  "pl",  "Player" },
    { "Trident_tri0", "tri", "Triada" },
    { "Trident_pir0", "pir", "Pirates" },
    { "Trident_pat0", "pat", "Patrol" },
    { "Trident_nav0", "nav", "Navy" },
    { "Trident_ino0", "ino", "INOCO" },
    { "Trident_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsHrimturs[] = {
    { "Hrimturs_pl0",  "pl",  "Player" },
    { "Hrimturs_tri0", "tri", "Triada" },
    { "Hrimturs_pir0", "pir", "Pirates" },
    { "Hrimturs_pat0", "pat", "Patrol" },
    { "Hrimturs_nav0", "nav", "Navy" },
    { "Hrimturs_ino0", "ino", "INOCO" },
    { "Hrimturs_uss0", "uss", "USS" },
};
constexpr HullSkinSpec kSkinsWyvern[] = {
    { "Wyvern_pl0", "pl", "Player" },
};
constexpr HullSkinSpec kSkinsGunslinger[] = {
    { "Gunslinger_pl0",  "pl",  "Player" },
    { "Gunslinger_tri0", "tri", "Triada" },
    { "Gunslinger_pir0", "pir", "Pirates" },
    { "Gunslinger_pat0", "pat", "Patrol" },
    { "Gunslinger_ino0", "ino", "INOCO" },
    { "Gunslinger_uss0", "uss", "USS" },
};

struct HullSkinTable {
    const HullSkinSpec* items;
    size_t              count;
};

#define SKIN_ENTRY(arr) { arr, sizeof(arr) / sizeof(arr[0]) }
constexpr HullSkinTable kHullSkinTables[] = {
    SKIN_ENTRY(kSkinsBrigand),
    SKIN_ENTRY(kSkinsHatchet),
    SKIN_ENTRY(kSkinsHammerhead),
    SKIN_ENTRY(kSkinsYari),
    SKIN_ENTRY(kSkinsNaginata),
    SKIN_ENTRY(kSkinsExcalibur),
    SKIN_ENTRY(kSkinsTieFly),
    SKIN_ENTRY(kSkinsStormcrow),
    SKIN_ENTRY(kSkinsRaptor),
    SKIN_ENTRY(kSkinsCleaner),
    SKIN_ENTRY(kSkinsBident),
    SKIN_ENTRY(kSkinsExcaliburWolf),
    SKIN_ENTRY(kSkinsEvilEye),
    SKIN_ENTRY(kSkinsTiger),
    SKIN_ENTRY(kSkinsTrident),
    SKIN_ENTRY(kSkinsHrimturs),
    SKIN_ENTRY(kSkinsWyvern),
    SKIN_ENTRY(kSkinsGunslinger),
};
#undef SKIN_ENTRY
static_assert(sizeof(kHullSkinTables) / sizeof(kHullSkinTables[0]) == sizeof(kHulls) / sizeof(kHulls[0]),
              "kHullSkinTables must match kHulls");

struct PilotVariantPair {
    const char* baseXml;
    const char* altXml;
};
constexpr PilotVariantPair kPilotVariants[] = {
    { "Hero",    "MP_Hero_B" },
    { "Ace",     "MP_Ace_B" },
    { "Corsair", "MP_Corsair_B" },
    { "Phantom", "MP_Phantom_B" },
    { "Viper",   "MP_Viper_B" },
    { "Astra",   "MP_Astra_B" },
    { "Heretic", "MP_Heretic_B" },
    { "El",      "MP_El_B" },
};

constexpr ModuleSpec kBigGuns[] = {
    { "",     "[Empty]",              0u },
    { "HC1",  "Heavy Cannon Mk1",   300u },
    { "HC2",  "Heavy Cannon Mk2",   950u },
    { "VC1",  "Volcano Mk1",       1200u },
    { "PC1",  "Plasma Cannon Mk1", 3200u },
    { "LC1",  "Laser Cannon Mk1",  3500u },
    { "VC2",  "Volcano Mk2",       4000u },
    { "LC2",  "Laser Cannon Mk2", 11000u },
    { "PLC1", "Pulse Laser Mk1",  30000u },
    { "RG1",  "Railgun Mk1",      95000u },
    { "PC2",  "Plasma Cannon Mk2",190000u },
    { "PLC2", "Pulse Laser Mk2",  250000u },
};

constexpr ModuleSpec kSmallGuns[] = {
    { "",     "[Empty]",              0u },
    { "CG1",  "Chain Gun Mk1",      150u },
    { "CG2",  "Chain Gun Mk2",      500u },
    { "AC1",  "Autocannon Mk1",    1600u },
    { "AC2",  "Autocannon Mk2",    4500u },
    { "BSL1", "Small Laser Mk1",   6000u },
    { "ASG",  "Anti-Shield Gun",   7500u },
    { "AC3",  "Autocannon Mk3",   14000u },
};

constexpr ModuleSpec kRockets[] = {
    { "",      "[Empty]",             0u },
    { "MM",    "Micro-Missiles",     10u },
    { "DF",    "Doubtfire Unguided", 20u },
    { "SRM1",  "SRM-1 Homing",       40u },
    { "SRM2",  "SRM-2 Homing",      110u },
    { "LRM1",  "LRM-1 Long Range",  120u },
    { "LRM2",  "LRM-2 Long Range",  350u },
    { "SRM3",  "SRM-3 Heavy",       450u },
    { "T1",    "Torpedo Mk1",       600u },
    { "LRM3",  "LRM-3 Heavy",      1200u },
    { "T2",    "Torpedo Mk2",      3000u },
    { "MIRV1", "MIRV Cluster Mk1", 4000u },
    { "MIRV2", "MIRV Cluster Mk2",12000u },
};

constexpr ModuleSpec kTurrets[] = {
    { "",              "[Empty]",                   0u },
    { "Turret_BG1",    "Heavy Turret BG1",       1100u },
    { "Turret_BG2",    "Twin Cannon Turret BG2", 2400u },
    { "Turret_BG3",    "Volcano Turret BG3",     5800u },
    { "Turret_BG5",    "Plasma Turret BG5",      7000u },
    { "Turret_BG7",    "Pulse Turret BG7",       8500u },
    { "Turret_AG",     "Anti-Fighter Turret AG",10000u },
    { "Turret_Repair", "Repair Beam Turret",    10000u },
    { "Turret_BG4",    "Heavy Laser Turret BG4",17000u },
    { "Turret_BG8",    "Heavy Plasma Turret BG8",23000u },
    { "Turret_BG10",   "Rail Turret BG10",      62000u },
    { "Turret_BG9",    "Beam Turret BG9",       99000u },
    { "Turret_BG6",    "Assault Turret BG6",   100000u },
};

constexpr ModuleSpec kFighterSystems[] = {
    { "",         "[Empty]",                  0u },
    { "ECM1",     "ECM Jammer Mk1",         300u },
    { "LRS1",     "Long Range Radar Mk1",   400u },
    { "WBoost1",  "Weapon Booster Mk1",     800u },
    { "ECM2",     "ECM Jammer Mk2",         900u },
    { "Stealth1", "Stealth Cloak Mk1",      950u },
    { "ShAmp1",   "Shield Booster Mk1",    1200u },
    { "EngAmp1",  "Engine Amp Mk1",        1400u },
    { "AMS1",     "Anti-Missile Sys Mk1",  1500u },
    { "RBot1",    "Repair Bot Mk1",        1500u },
    { "LRS2",     "Long Range Radar Mk2",  1600u },
    { "ECM3",     "ECM Jammer Mk3",        2500u },
    { "WBoost2",  "Weapon Booster Mk2",    2500u },
    { "LRRNB1",   "Flight Repair Drone 1", 2800u },
    { "Stealth2", "Stealth Cloak Mk2",     3500u },
    { "EngAmp2",  "Engine Amp Mk2",        4500u },
    { "ShAmp2",   "Shield Booster Mk2",    4900u },
    { "RBot2",    "Repair Bot Mk2",        5000u },
    { "AMS2",     "Anti-Missile Sys Mk2",  5500u },
    { "LRS3",     "Long Range Radar Mk3",  5600u },
    { "LRRNB2",   "Flight Repair Drone 2",10000u },
    { "EngAmp3",  "Engine Amp Mk3",       14000u },
    { "ECM4",     "ECM Jammer Mk4",       18500u },
    { "ShAmp3",   "Shield Booster Mk3",   19000u },
    { "LRS4",     "Long Range Radar Mk4", 19000u },
    { "ALS1",     "Laser Dissipator ALS1",80000u },
};

constexpr ModuleSpec kBaseSystems[] = {
    { "",          "[Empty]",                   0u },
    { "BS_LRS1",   "Base Long Radar Mk1",    1200u },
    { "BS_ECM1",   "Base Fleet AMS/ECM Mk1", 4500u },
    { "BS_LRS2",   "Base Long Radar Mk2",    7500u },
    { "BS_RBot1",  "Base Repair System Mk1", 8000u },
    { "BS_ShAmp1", "Base Shield Gen Mk1",    9000u },
    { "BS_ECM2",   "Base Fleet AMS/ECM Mk2",18000u },
    { "BS_ShAmp2", "Base Shield Gen Mk2",   31000u },
    { "BS_RBot2",  "Base Repair System Mk2",35000u },
    { "BS_LRS3",   "Base Long Radar Mk3",   45000u },
    { "BS_ECM3",   "Base Fleet AMS/ECM Mk3",65000u },
    { "BS_RBot3",  "Base Repair System Mk3",155000u },
    { "BS_ShAmp3", "Base Shield Gen Mk3",   200000u },
};

constexpr PilotSpec kBasePilots[] = {
    { "BasePilot",     "Base Commander",    "Standard Mothership Crew",      0u },
    { "Astra",         "Astra",             "Systems & Repair Specialist",2500u },
    { "PirateAdmiral", "Pirate Admiral",    "Veteran Capital Commander",  5000u },
    { "NAVYAce",       "NAVY Ace",          "Elite Tactical Commander",   6000u },
    { "El",            "El (Hero)",         "Master Systems & EW Leader",10000u },
};

constexpr PilotSpec kFighterPilots[] = {
    { "PirateRookie",  "Pirate Rookie",  "Rookie Pilot",              0u },
    { "PatrolPilot",   "Patrol Pilot",   "Systems & Gunnery",      1000u },
    { "Hero",          "Hero",           "Balanced All-Rounder",   2000u },
    { "Heretic",       "Heretic",        "Systems & Gunnery",      3000u },
    { "Astra",         "Astra",          "Systems & Repair",       3500u },
    { "Ace",           "Ace",            "Sniper / Gunnery",       4500u },
    { "Corsair",       "Corsair",        "Missiles & Salvo",       5000u },
    { "Phantom",       "Phantom",        "Shield Polarization",    5500u },
    { "PatrolOfficer", "Patrol Officer", "Multi-Role Officer",     6000u },
    { "PirateTough",   "Pirate Tough",   "Aggressive Dogfighter",  6500u },
    { "NAVYOfficer",   "NAVY Officer",   "Tactics & Gunnery",      8000u },
    { "PirateCaptain", "Pirate Captain", "Veteran Wing Leader",    9500u },
    { "Viper",         "Viper",          "High-Skill Interceptor",12000u },
    { "NAVYAce",       "NAVY Ace",       "Elite Tactics Ace",     15000u },
    { "El",            "El",             "EW / Systems Master",   18000u },
    { "SuperViper",    "Super Viper",    "Top-Tier Interceptor",  22000u },
    { "TriadaAgent",   "Triada Agent",   "Elite Triada Operative",28000u },
};

template <size_t N>
uint8_t FindModuleIdx(const ModuleSpec (&arr)[N], const char* xmlName) {
    if (!xmlName || !xmlName[0]) return 0;
    for (size_t i = 0; i < N; ++i) {
        if (std::strcmp(arr[i].xmlName, xmlName) == 0) {
            return static_cast<uint8_t>(i);
        }
    }
    return 0;
}

template <size_t N>
uint8_t FindHullIdx(const HullSpec (&arr)[N], const char* xmlName) {
    if (!xmlName || !xmlName[0]) return 0;
    for (size_t i = 0; i < N; ++i) {
        if (std::strcmp(arr[i].xmlName, xmlName) == 0) {
            return static_cast<uint8_t>(i);
        }
    }
    return 0;
}

template <size_t N>
uint8_t FindPilotIdx(const PilotSpec (&arr)[N], const char* xmlName) {
    if (!xmlName || !xmlName[0]) return 0;
    for (size_t i = 0; i < N; ++i) {
        if (std::strcmp(arr[i].xmlName, xmlName) == 0) {
            return static_cast<uint8_t>(i);
        }
    }
    return 0;
}

enum class PilotRole {
    BalancedLeader,
    SniperGunner,
    MissileMaster,
    SupportRepair,
    ShieldEw,
    Interceptor,
};

PilotRole ClassifyPilotRole(const char* xmlName) {
    if (!xmlName || !xmlName[0]) return PilotRole::BalancedLeader;
    if (std::strcmp(xmlName, "Ace") == 0 ||
        std::strcmp(xmlName, "NAVYOfficer") == 0 ||
        std::strcmp(xmlName, "NAVYAce") == 0 ||
        std::strcmp(xmlName, "TriadaAgent") == 0) {
        return PilotRole::SniperGunner;
    }
    if (std::strcmp(xmlName, "Corsair") == 0 ||
        std::strcmp(xmlName, "PirateCaptain") == 0) {
        return PilotRole::MissileMaster;
    }
    if (std::strcmp(xmlName, "Astra") == 0 ||
        std::strcmp(xmlName, "El") == 0) {
        return PilotRole::SupportRepair;
    }
    if (std::strcmp(xmlName, "Phantom") == 0 ||
        std::strcmp(xmlName, "Heretic") == 0 ||
        std::strcmp(xmlName, "PatrolPilot") == 0 ||
        std::strcmp(xmlName, "PatrolOfficer") == 0) {
        return PilotRole::ShieldEw;
    }
    if (std::strcmp(xmlName, "Viper") == 0 ||
        std::strcmp(xmlName, "SuperViper") == 0 ||
        std::strcmp(xmlName, "PirateTough") == 0 ||
        std::strcmp(xmlName, "PirateRookie") == 0) {
        return PilotRole::Interceptor;
    }
    return PilotRole::BalancedLeader;
}

struct UpgradeTrack {
    uint8_t*          target = nullptr;
    const ModuleSpec* table = nullptr;
    uint8_t           ladder[12] = {};
    uint8_t           ladderLen = 0;
    int8_t            rung = -1;
    uint32_t          curCost = 0;
    uint8_t           priority = 5;
    uint8_t           weightNum = 10;
    uint8_t           topWeightNum = 10;
    bool              deferInit = false;
};

template <size_t N>
void BuildTrackLadder(UpgradeTrack& tr, uint8_t* target, const ModuleSpec (&table)[N],
                      const char* const* names, size_t count,
                      uint8_t priority, uint8_t weightNum = 10,
                      uint8_t topWeightNum = 10, bool deferInit = false) {
    tr = UpgradeTrack{};
    tr.target = target;
    tr.table = table;
    tr.priority = priority;
    tr.weightNum = weightNum;
    tr.topWeightNum = topWeightNum;
    tr.deferInit = deferInit;
    for (size_t i = 0; i < count && tr.ladderLen < 12; ++i) {
        const uint8_t idx = FindModuleIdx(table, names[i]);
        if (idx != 0) {
            tr.ladder[tr.ladderLen++] = idx;
        }
    }
}

void RunUpgradeTracks(UpgradeTrack* tracks, size_t count, uint32_t budgetCredits) {
    uint32_t spent = 0;

    // Phase 1: Install base tier (rung 0) on every slot in priority order.
    bool fittedAny = true;
    while (fittedAny) {
        fittedAny = false;
        size_t bestIdx = count;
        for (size_t i = 0; i < count; ++i) {
            const UpgradeTrack& tr = tracks[i];
            if (tr.rung >= 0 || tr.ladderLen == 0) continue;
            const uint32_t cost0 = tr.table[tr.ladder[0]].cost;
            if (spent + cost0 > budgetCredits) continue;
            if (bestIdx == count) {
                bestIdx = i;
            } else {
                const UpgradeTrack& best = tracks[bestIdx];
                const uint8_t dA = tr.deferInit ? 1u : 0u;
                const uint8_t dB = best.deferInit ? 1u : 0u;
                if (dA != dB ? (dA < dB) : (tr.priority < best.priority)) {
                    bestIdx = i;
                }
            }
        }
        if (bestIdx < count) {
            UpgradeTrack& tr = tracks[bestIdx];
            tr.rung = 0;
            tr.curCost = tr.table[tr.ladder[0]].cost;
            *tr.target = tr.ladder[0];
            spent += tr.curCost;
            fittedAny = true;
        }
    }

    // Phase 2: Iteratively upgrade whichever affordable slot offers the next weighted tier.
    while (true) {
        size_t bestIdx = count;
        uint64_t bestScore = 0;
        for (size_t i = 0; i < count; ++i) {
            const UpgradeTrack& tr = tracks[i];
            const int nextRung = static_cast<int>(tr.rung) + 1;
            if (nextRung >= static_cast<int>(tr.ladderLen)) continue;
            const uint32_t nextCost = tr.table[tr.ladder[nextRung]].cost;
            const uint32_t delta = (nextCost > tr.curCost) ? (nextCost - tr.curCost) : 0u;
            if (spent + delta > budgetCredits) continue;

            const uint8_t w = (nextRung == static_cast<int>(tr.ladderLen) - 1)
                ? tr.topWeightNum
                : tr.weightNum;
            const uint64_t score = static_cast<uint64_t>(nextCost) * static_cast<uint64_t>(w);
            if (bestIdx == count) {
                bestIdx = i;
                bestScore = score;
            } else {
                const UpgradeTrack& best = tracks[bestIdx];
                if (score < bestScore ||
                    (score == bestScore && (tr.rung < best.rung ||
                    (tr.rung == best.rung && tr.priority < best.priority)))) {
                    bestIdx = i;
                    bestScore = score;
                }
            }
        }
        if (bestIdx == count) break;
        UpgradeTrack& tr = tracks[bestIdx];
        const int nextRung = static_cast<int>(tr.rung) + 1;
        const uint32_t nextCost = tr.table[tr.ladder[nextRung]].cost;
        if (nextCost > tr.curCost) {
            spent += (nextCost - tr.curCost);
        }
        tr.rung = static_cast<int8_t>(nextRung);
        tr.curCost = nextCost;
        *tr.target = tr.ladder[nextRung];
    }
}

uint32_t ComputeUnitDemandWeight(const PilotSlotLoadout& slot) {
    if (!slot.active) return 0u;
    const HullSpec& hull = GetHullSpecSafe(slot.hullIdx);
    const uint32_t w = static_cast<uint32_t>(hull.bigGuns) * 9u
                     + static_cast<uint32_t>(hull.smallGuns) * 2u
                     + static_cast<uint32_t>(hull.rockets) * 2u
                     + static_cast<uint32_t>(hull.systems) * 3u;
    return (w > 4u) ? w : 4u;
}

} // namespace

const BaseVariantSpec* GetBaseVariantCatalog(size_t& outCount) {
    outCount = kMaxBaseVariants;
    return kBaseVariants;
}
const HullSpec* GetHullCatalog(size_t& outCount) {
    outCount = sizeof(kHulls) / sizeof(kHulls[0]);
    return kHulls;
}
const ModuleSpec* GetBigGunCatalog(size_t& outCount) {
    outCount = sizeof(kBigGuns) / sizeof(kBigGuns[0]);
    return kBigGuns;
}
const ModuleSpec* GetSmallGunCatalog(size_t& outCount) {
    outCount = sizeof(kSmallGuns) / sizeof(kSmallGuns[0]);
    return kSmallGuns;
}
const ModuleSpec* GetRocketCatalog(size_t& outCount) {
    outCount = sizeof(kRockets) / sizeof(kRockets[0]);
    return kRockets;
}
const ModuleSpec* GetTurretCatalog(size_t& outCount) {
    outCount = sizeof(kTurrets) / sizeof(kTurrets[0]);
    return kTurrets;
}
const ModuleSpec* GetFighterSystemCatalog(size_t& outCount) {
    outCount = sizeof(kFighterSystems) / sizeof(kFighterSystems[0]);
    return kFighterSystems;
}
const ModuleSpec* GetBaseSystemCatalog(size_t& outCount) {
    outCount = sizeof(kBaseSystems) / sizeof(kBaseSystems[0]);
    return kBaseSystems;
}
const PilotSpec* GetBasePilotCatalog(size_t& outCount) {
    outCount = sizeof(kBasePilots) / sizeof(kBasePilots[0]);
    return kBasePilots;
}
const PilotSpec* GetFighterPilotCatalog(size_t& outCount) {
    outCount = sizeof(kFighterPilots) / sizeof(kFighterPilots[0]);
    return kFighterPilots;
}
const HullSkinSpec* GetHullSkins(uint8_t hullIdx, size_t& outCount) {
    const size_t n = sizeof(kHullSkinTables) / sizeof(kHullSkinTables[0]);
    const HullSkinTable& tbl = kHullSkinTables[(hullIdx < n) ? hullIdx : 0];
    outCount = tbl.count;
    return tbl.items;
}

const BaseVariantSpec& GetBaseVariantSpecSafe(uint8_t variantIdx) {
    return kBaseVariants[(variantIdx < kMaxBaseVariants) ? variantIdx : 0];
}
const HullSpec& GetHullSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kHulls) / sizeof(kHulls[0]);
    return kHulls[(idx < n) ? idx : 0];
}
const ModuleSpec& GetBigGunSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kBigGuns) / sizeof(kBigGuns[0]);
    return kBigGuns[(idx < n) ? idx : 0];
}
const ModuleSpec& GetSmallGunSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kSmallGuns) / sizeof(kSmallGuns[0]);
    return kSmallGuns[(idx < n) ? idx : 0];
}
const ModuleSpec& GetRocketSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kRockets) / sizeof(kRockets[0]);
    return kRockets[(idx < n) ? idx : 0];
}
const ModuleSpec& GetTurretSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kTurrets) / sizeof(kTurrets[0]);
    return kTurrets[(idx < n) ? idx : 0];
}
const ModuleSpec& GetFighterSystemSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kFighterSystems) / sizeof(kFighterSystems[0]);
    return kFighterSystems[(idx < n) ? idx : 0];
}
const ModuleSpec& GetBaseSystemSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kBaseSystems) / sizeof(kBaseSystems[0]);
    return kBaseSystems[(idx < n) ? idx : 0];
}
const PilotSpec& GetBasePilotSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kBasePilots) / sizeof(kBasePilots[0]);
    return kBasePilots[(idx < n) ? idx : 0];
}
const PilotSpec& GetFighterPilotSpecSafe(uint8_t idx) {
    const size_t n = sizeof(kFighterPilots) / sizeof(kFighterPilots[0]);
    return kFighterPilots[(idx < n) ? idx : 0];
}

const char* ResolveHullSkinXmlName(uint8_t hullIdx, uint8_t skinIdx) {
    size_t skinCnt = 0;
    const HullSkinSpec* skins = GetHullSkins(hullIdx, skinCnt);
    if (skins && skinCnt > 0) {
        return skins[(skinIdx < skinCnt) ? skinIdx : 0].xmlName;
    }
    return GetHullSpecSafe(hullIdx).xmlName;
}

uint8_t FindHullSkinByFaction(uint8_t hullIdx, const char* factionKey) {
    if (!factionKey || !factionKey[0]) return 0;
    size_t skinCnt = 0;
    const HullSkinSpec* skins = GetHullSkins(hullIdx, skinCnt);
    if (!skins || skinCnt == 0) return 0;
    for (size_t i = 0; i < skinCnt; ++i) {
        if (std::strcmp(skins[i].factionKey, factionKey) == 0) {
            return static_cast<uint8_t>(i);
        }
    }
    // Fallback for factions not available on every hull (e.g., Navy -> Triada/USS)
    if (std::strcmp(factionKey, "nav") == 0) {
        for (size_t i = 0; i < skinCnt; ++i) {
            if (std::strcmp(skins[i].factionKey, "uss") == 0) return static_cast<uint8_t>(i);
        }
    }
    return 0;
}

uint8_t FindBaseVariantByFaction(const char* factionKey) {
    if (!factionKey || !factionKey[0]) return 0;
    for (size_t i = 0; i < kMaxBaseVariants; ++i) {
        if (kBaseVariants[i].factionKey && kBaseVariants[i].factionKey[0] &&
            std::strcmp(kBaseVariants[i].factionKey, factionKey) == 0) {
            return static_cast<uint8_t>(i);
        }
    }
    return 0;
}

bool PilotHasAltVariant(const char* pilotXmlName) {
    if (!pilotXmlName || !pilotXmlName[0]) return false;
    for (const auto& pair : kPilotVariants) {
        if (std::strcmp(pair.baseXml, pilotXmlName) == 0) {
            return true;
        }
    }
    return false;
}

const char* ResolvePilotVariantXmlName(const char* pilotXmlName, uint8_t variant) {
    if (!pilotXmlName || !pilotXmlName[0]) return pilotXmlName;
    if (variant != 0u) {
        for (const auto& pair : kPilotVariants) {
            if (std::strcmp(pair.baseXml, pilotXmlName) == 0) {
                return pair.altXml;
            }
        }
    }
    return pilotXmlName;
}

void SanitizeFleetConfig(PlayerFleetConfig& cfg) {
    size_t cnt = 0;
    GetBasePilotCatalog(cnt);
    if (cfg.base.pilotIdx >= cnt) cfg.base.pilotIdx = 0;
    if (cfg.base.hullVariant >= kMaxBaseVariants) cfg.base.hullVariant = 0;
    const PilotSpec& basePilot = GetBasePilotSpecSafe(cfg.base.pilotIdx);
    cfg.base.pilotVariant = (cfg.base.pilotVariant != 0u && PilotHasAltVariant(basePilot.xmlName)) ? 1u : 0u;

    GetTurretCatalog(cnt);
    for (size_t t = 0; t < kMaxBaseTurrets; ++t) {
        if (cfg.base.turrets[t] >= cnt) cfg.base.turrets[t] = 0;
    }
    GetBaseSystemCatalog(cnt);
    for (size_t s = 0; s < kMaxBaseSystems; ++s) {
        if (cfg.base.systems[s] >= cnt) cfg.base.systems[s] = 0;
    }

    size_t hullCnt = 0, pilotCnt = 0, bgCnt = 0, sgCnt = 0, rkCnt = 0, fsCnt = 0;
    GetHullCatalog(hullCnt);
    GetFighterPilotCatalog(pilotCnt);
    GetBigGunCatalog(bgCnt);
    GetSmallGunCatalog(sgCnt);
    GetRocketCatalog(rkCnt);
    GetFighterSystemCatalog(fsCnt);

    for (size_t p = 0; p < kMaxPilotSlots; ++p) {
        PilotSlotLoadout& slot = cfg.pilots[p];
        slot.active = slot.active ? 1u : 0u;
        if (slot.pilotIdx >= pilotCnt) slot.pilotIdx = 0;
        if (slot.hullIdx >= hullCnt) slot.hullIdx = 0;
        size_t skinCnt = 0;
        GetHullSkins(slot.hullIdx, skinCnt);
        if (slot.skinIdx >= skinCnt) slot.skinIdx = 0;
        const PilotSpec& fighterPilot = GetFighterPilotSpecSafe(slot.pilotIdx);
        slot.pilotVariant = (slot.pilotVariant != 0u && PilotHasAltVariant(fighterPilot.xmlName)) ? 1u : 0u;

        const HullSpec& hull = GetHullSpecSafe(slot.hullIdx);
        for (size_t i = 0; i < kMaxFighterSlots; ++i) {
            if (i >= hull.bigGuns || slot.bigGuns[i] >= bgCnt) slot.bigGuns[i] = 0;
            if (i >= hull.smallGuns || slot.smallGuns[i] >= sgCnt) slot.smallGuns[i] = 0;
            if (i >= hull.rockets || slot.rockets[i] >= rkCnt) slot.rockets[i] = 0;
            if (i >= hull.systems || slot.systems[i] >= fsCnt) slot.systems[i] = 0;
        }
    }
}

uint32_t ComputeBaseModulesCost(const BaseLoadout& base) {
    uint32_t total = 0u;
    for (size_t t = 0; t < kMaxBaseTurrets; ++t) {
        total += GetTurretSpecSafe(base.turrets[t]).cost;
    }
    for (size_t s = 0; s < kMaxBaseSystems; ++s) {
        total += GetBaseSystemSpecSafe(base.systems[s]).cost;
    }
    return total;
}

uint32_t ComputeBaseCost(const BaseLoadout& base) {
    return GetBasePilotSpecSafe(base.pilotIdx).cost + ComputeBaseModulesCost(base);
}

uint32_t ComputePilotModulesCost(const PilotSlotLoadout& slot) {
    if (!slot.active) return 0u;
    const HullSpec& hull = GetHullSpecSafe(slot.hullIdx);
    uint32_t total = 0u;
    for (uint8_t i = 0; i < hull.bigGuns && i < kMaxFighterSlots; ++i) {
        total += GetBigGunSpecSafe(slot.bigGuns[i]).cost;
    }
    for (uint8_t i = 0; i < hull.smallGuns && i < kMaxFighterSlots; ++i) {
        total += GetSmallGunSpecSafe(slot.smallGuns[i]).cost;
    }
    for (uint8_t i = 0; i < hull.rockets && i < kMaxFighterSlots; ++i) {
        total += GetRocketSpecSafe(slot.rockets[i]).cost;
    }
    for (uint8_t i = 0; i < hull.systems && i < kMaxFighterSlots; ++i) {
        total += GetFighterSystemSpecSafe(slot.systems[i]).cost;
    }
    return total;
}

uint32_t ComputePilotSlotCost(const PilotSlotLoadout& slot) {
    if (!slot.active) return 0u;
    const HullSpec& hull = GetHullSpecSafe(slot.hullIdx);
    return hull.cost + GetFighterPilotSpecSafe(slot.pilotIdx).cost + ComputePilotModulesCost(slot);
}

uint32_t ComputeFleetCost(const PlayerFleetConfig& cfg) {
    uint32_t total = ComputeBaseCost(cfg.base);
    for (size_t p = 0; p < kMaxPilotSlots; ++p) {
        total += ComputePilotSlotCost(cfg.pilots[p]);
    }
    return total;
}

uint8_t CountActivePilots(const PlayerFleetConfig& cfg) {
    uint8_t count = 0;
    for (size_t p = 0; p < kMaxPilotSlots; ++p) {
        if (cfg.pilots[p].active) ++count;
    }
    return count;
}

void StripBaseModules(BaseLoadout& base) {
    std::memset(base.turrets, 0, sizeof(base.turrets));
    std::memset(base.systems, 0, sizeof(base.systems));
}

void StripPilotModules(PilotSlotLoadout& slot) {
    std::memset(slot.bigGuns, 0, sizeof(slot.bigGuns));
    std::memset(slot.smallGuns, 0, sizeof(slot.smallGuns));
    std::memset(slot.rockets, 0, sizeof(slot.rockets));
    std::memset(slot.systems, 0, sizeof(slot.systems));
}

uint32_t ComputeAutoEquipBudgetForBase(const PlayerFleetConfig& cfg, uint32_t totalBudgetCredits) {
    PlayerFleetConfig copy = cfg;
    StripBaseModules(copy.base);
    const uint32_t fixedCost = ComputeFleetCost(copy);
    if (totalBudgetCredits <= fixedCost) return 0u;
    const uint32_t remaining = totalBudgetCredits - fixedCost;

    uint32_t unequippedOthers = 0u;
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        if (cfg.pilots[i].active && ComputePilotModulesCost(cfg.pilots[i]) == 0u) {
            ++unequippedOthers;
        }
    }
    return (unequippedOthers > 0u) ? (remaining / (1u + unequippedOthers)) : remaining;
}

uint32_t ComputeAutoEquipBudgetForPilot(const PlayerFleetConfig& cfg, size_t pilotSlotIdx, uint32_t totalBudgetCredits) {
    if (pilotSlotIdx >= kMaxPilotSlots) return 0u;
    PlayerFleetConfig copy = cfg;
    copy.pilots[pilotSlotIdx].active = 1u;
    StripPilotModules(copy.pilots[pilotSlotIdx]);
    const uint32_t fixedCost = ComputeFleetCost(copy);
    if (totalBudgetCredits <= fixedCost) return 0u;
    const uint32_t remaining = totalBudgetCredits - fixedCost;

    uint32_t unequippedOthers = (ComputeBaseModulesCost(cfg.base) == 0u) ? 1u : 0u;
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        if (i != pilotSlotIdx && cfg.pilots[i].active && ComputePilotModulesCost(cfg.pilots[i]) == 0u) {
            ++unequippedOthers;
        }
    }
    return (unequippedOthers > 0u) ? (remaining / (1u + unequippedOthers)) : remaining;
}

void AutoEquipPilotSlot(PilotSlotLoadout& slot, uint32_t approxTierCredits) {
    StripPilotModules(slot);
    const HullSpec& hull = GetHullSpecSafe(slot.hullIdx);
    const PilotRole role = ClassifyPilotRole(GetFighterPilotSpecSafe(slot.pilotIdx).xmlName);

    static constexpr const char* kBgSniper[]  = { "HC1", "HC2", "VC1", "LC1", "LC2", "PLC1", "RG1", "PC2", "PLC2" };
    static constexpr const char* kBgInterc[]  = { "HC1", "HC2", "VC1", "PC1", "VC2", "LC2", "PLC1", "RG1", "PC2", "PLC2" };
    static constexpr const char* kBgDefault[] = { "HC1", "HC2", "VC1", "PC1", "LC1", "LC2", "PLC1", "RG1", "PC2", "PLC2" };

    static constexpr const char* kSgHeavy[]   = { "CG1", "CG2", "AC1", "AC2", "ASG", "AC3" };
    static constexpr const char* kSgFast[]    = { "CG1", "CG2", "AC1", "AC2", "BSL1", "ASG", "AC3" };

    static constexpr const char* kRkSalvo[]   = { "SRM1", "SRM2", "SRM3", "T1", "LRM3", "T2", "MIRV1", "MIRV2" };
    static constexpr const char* kRkRange[]   = { "SRM1", "SRM2", "LRM2", "LRM3", "MIRV1", "MIRV2" };
    static constexpr const char* kRkDefault[] = { "SRM1", "SRM2", "SRM3", "LRM3", "T2", "MIRV1", "MIRV2" };

    static constexpr const char* kSysSh[]     = { "ShAmp1", "ShAmp2", "ShAmp3" };
    static constexpr const char* kSysEcm[]    = { "ECM1", "ECM2", "ECM3", "ECM4" };
    static constexpr const char* kSysEcmAls[] = { "ECM1", "ECM2", "ECM3", "ECM4", "ALS1" };
    static constexpr const char* kSysLrs[]    = { "LRS1", "LRS2", "LRS3", "LRS4" };
    static constexpr const char* kSysLrsAls[] = { "LRS1", "LRS2", "LRS3", "LRS4", "ALS1" };
    static constexpr const char* kSysRepair[] = { "RBot1", "LRRNB1", "LRRNB2" };
    static constexpr const char* kSysBot[]    = { "RBot1", "RBot2" };
    static constexpr const char* kSysBotAls[] = { "RBot1", "RBot2", "ALS1" };
    static constexpr const char* kSysWb[]     = { "WBoost1", "WBoost2" };
    static constexpr const char* kSysWbAls[]  = { "WBoost1", "WBoost2", "ALS1" };
    static constexpr const char* kSysHero[]   = { "WBoost1", "RBot1", "WBoost2", "RBot2" };
    static constexpr const char* kSysHeroAls[]= { "WBoost1", "RBot1", "WBoost2", "RBot2", "ALS1" };
    static constexpr const char* kSysEng[]    = { "EngAmp1", "EngAmp2", "EngAmp3" };
    static constexpr const char* kSysEngAls[] = { "EngAmp1", "EngAmp2", "EngAmp3", "ALS1" };
    static constexpr const char* kSysAms[]    = { "AMS1", "AMS2", "ECM3", "ECM4" };
    static constexpr const char* kSysAmsAls[] = { "AMS1", "AMS2", "ECM3", "ECM4", "ALS1" };
    static constexpr const char* kSysWbBot[]  = { "WBoost1", "WBoost2", "RBot2" };

    UpgradeTrack tracks[kMaxFighterSlots * 4] = {};
    size_t trackCount = 0;

    const char* const* bgNames = kBgDefault;
    size_t bgLen = sizeof(kBgDefault) / sizeof(kBgDefault[0]);
    uint8_t bgWeight = 9;
    if (role == PilotRole::SniperGunner) {
        bgNames = kBgSniper;
        bgLen = sizeof(kBgSniper) / sizeof(kBgSniper[0]);
        bgWeight = 8;
    } else if (role == PilotRole::Interceptor || role == PilotRole::MissileMaster) {
        bgNames = kBgInterc;
        bgLen = sizeof(kBgInterc) / sizeof(kBgInterc[0]);
    }
    for (uint8_t i = 0; i < hull.bigGuns && i < kMaxFighterSlots; ++i) {
        BuildTrackLadder(tracks[trackCount++], &slot.bigGuns[i], kBigGuns, bgNames, bgLen, 0, bgWeight, bgWeight);
    }

    const bool fastSg = (role == PilotRole::SniperGunner || role == PilotRole::Interceptor || role == PilotRole::BalancedLeader);
    const char* const* sgNames = fastSg ? kSgFast : kSgHeavy;
    const size_t sgLen = fastSg ? (sizeof(kSgFast) / sizeof(kSgFast[0])) : (sizeof(kSgHeavy) / sizeof(kSgHeavy[0]));
    const uint8_t sgPri = (role == PilotRole::MissileMaster) ? 1 : 0;
    const uint8_t sgWeight = (role == PilotRole::Interceptor) ? 8 : 9;
    for (uint8_t i = 0; i < hull.smallGuns && i < kMaxFighterSlots; ++i) {
        BuildTrackLadder(tracks[trackCount++], &slot.smallGuns[i], kSmallGuns, sgNames, sgLen, sgPri, sgWeight, sgWeight);
    }

    const char* const* rkNames = kRkDefault;
    size_t rkLen = sizeof(kRkDefault) / sizeof(kRkDefault[0]);
    uint8_t rkPri = 1;
    uint8_t rkWeight = 10;
    if (role == PilotRole::MissileMaster) {
        rkNames = kRkSalvo;
        rkLen = sizeof(kRkSalvo) / sizeof(kRkSalvo[0]);
        rkPri = 0;
        rkWeight = 7;
    } else if (role == PilotRole::SniperGunner || role == PilotRole::SupportRepair) {
        rkNames = kRkRange;
        rkLen = sizeof(kRkRange) / sizeof(kRkRange[0]);
    }
    for (uint8_t i = 0; i < hull.rockets && i < kMaxFighterSlots; ++i) {
        BuildTrackLadder(tracks[trackCount++], &slot.rockets[i], kRockets, rkNames, rkLen, rkPri, rkWeight, rkWeight);
    }

    const uint8_t sysCount = std::min<uint8_t>(hull.systems, static_cast<uint8_t>(kMaxFighterSlots));
    for (uint8_t s = 0; s < sysCount; ++s) {
        const char* const* sNames = nullptr;
        size_t sLen = 0;
        uint8_t pri = static_cast<uint8_t>(1 + s);
        uint8_t wt = 10;
        uint8_t topWt = 10;

        auto setSys = [&](const auto& arr, uint8_t p, uint8_t w, uint8_t tw) {
            sNames = arr;
            sLen = sizeof(arr) / sizeof(arr[0]);
            pri = p;
            wt = w;
            topWt = tw;
        };

        switch (role) {
        case PilotRole::SupportRepair:
            if (s == 0) setSys(kSysRepair, 0, 7, 7);
            else if (s == 1) setSys(kSysSh, 2, 9, 9);
            else if (s == 2) setSys(kSysEcm, 3, 10, 10);
            else setSys(kSysLrsAls, 4, 10, 13);
            if (sysCount == 3 && s == 2) setSys(kSysEcmAls, 3, 10, 13);
            if (sysCount == 2 && s == 1) setSys(kSysSh, 2, 9, 9);
            break;
        case PilotRole::ShieldEw:
            if (s == 0) setSys(kSysSh, 0, 8, 8);
            else if (s == 1) setSys(kSysEcm, 2, 8, 8);
            else if (s == 2) {
                if (sysCount == 3) setSys(kSysLrsAls, 3, 9, 13);
                else setSys(kSysLrs, 3, 9, 9);
            } else {
                setSys(kSysBotAls, 4, 10, 13);
            }
            break;
        case PilotRole::SniperGunner:
            if (s == 0) setSys(kSysSh, 1, 9, 9);
            else if (s == 1) {
                if (sysCount == 2) setSys(kSysWbAls, 2, 8, 13);
                else setSys(kSysWb, 2, 8, 8);
            } else if (s == 2) {
                setSys(kSysLrsAls, 3, 9, 13);
            } else {
                setSys(kSysEcm, 4, 10, 10);
            }
            break;
        case PilotRole::MissileMaster:
            if (s == 0) setSys(kSysSh, 1, 9, 9);
            else if (s == 1) setSys(kSysAmsAls, 2, 9, 13);
            else if (s == 2) setSys(kSysLrs, 3, 10, 10);
            else setSys(kSysBot, 4, 10, 10);
            break;
        case PilotRole::Interceptor:
            if (s == 0) setSys(kSysSh, 1, 9, 9);
            else if (s == 1) {
                if (sysCount == 2) setSys(kSysEngAls, 2, 8, 13);
                else setSys(kSysEng, 2, 8, 8);
            } else if (s == 2) {
                setSys(kSysAmsAls, 3, 9, 13);
            } else {
                setSys(kSysWbBot, 4, 9, 10);
            }
            break;
        case PilotRole::BalancedLeader:
        default:
            if (s == 0) setSys(kSysSh, 1, 9, 9);
            else if (s == 1) {
                if (sysCount == 2) setSys(kSysHeroAls, 2, 9, 13);
                else setSys(kSysHero, 2, 9, 9);
            } else if (s == 2) {
                setSys(kSysEcmAls, 3, 10, 13);
            } else {
                setSys(kSysLrs, 4, 10, 10);
            }
            break;
        }
        if (sNames && sLen > 0) {
            BuildTrackLadder(tracks[trackCount++], &slot.systems[s], kFighterSystems, sNames, sLen, pri, wt, topWt);
        }
    }

    RunUpgradeTracks(tracks, trackCount, approxTierCredits);
}

void AutoEquipBaseLoadout(BaseLoadout& base, uint32_t approxTierCredits) {
    StripBaseModules(base);

    static constexpr const char* kTurMain[] = {
        "Turret_BG1", "Turret_BG2", "Turret_BG3", "Turret_BG5",
        "Turret_BG7", "Turret_BG4", "Turret_BG8", "Turret_BG10",
        "Turret_BG9", "Turret_BG6"
    };
    static constexpr const char* kTurAux[] = {
        "Turret_BG1", "Turret_BG2", "Turret_BG3", "Turret_AG",
        "Turret_BG4", "Turret_BG8", "Turret_BG10",
        "Turret_BG9", "Turret_BG6"
    };
    static constexpr const char* kBsSh[]  = { "BS_ShAmp1", "BS_ShAmp2", "BS_ShAmp3" };
    static constexpr const char* kBsBot[] = { "BS_RBot1", "BS_RBot2", "BS_RBot3" };
    static constexpr const char* kBsEcm[] = { "BS_ECM1", "BS_ECM2", "BS_ECM3" };
    static constexpr const char* kBsLrs[] = { "BS_LRS1", "BS_LRS2", "BS_LRS3" };
    static constexpr const char* kBsExt[] = { "BS_RBot1", "BS_ShAmp2", "BS_RBot2", "BS_RBot3", "BS_ShAmp3" };

    UpgradeTrack tracks[kMaxBaseTurrets + kMaxBaseSystems] = {};
    size_t trackCount = 0;

    for (size_t t = 0; t < kMaxBaseTurrets; ++t) {
        if (t < 3) {
            BuildTrackLadder(tracks[trackCount++], &base.turrets[t], kTurrets,
                             kTurMain, sizeof(kTurMain) / sizeof(kTurMain[0]), 0, 9, 9);
        } else {
            BuildTrackLadder(tracks[trackCount++], &base.turrets[t], kTurrets,
                             kTurAux, sizeof(kTurAux) / sizeof(kTurAux[0]), 1, 9, 9);
        }
    }

    BuildTrackLadder(tracks[trackCount++], &base.systems[0], kBaseSystems, kBsSh,  sizeof(kBsSh) / sizeof(kBsSh[0]),   2, 10, 10);
    BuildTrackLadder(tracks[trackCount++], &base.systems[1], kBaseSystems, kBsBot, sizeof(kBsBot) / sizeof(kBsBot[0]), 2, 10, 10);
    BuildTrackLadder(tracks[trackCount++], &base.systems[2], kBaseSystems, kBsEcm, sizeof(kBsEcm) / sizeof(kBsEcm[0]), 3, 10, 10);
    BuildTrackLadder(tracks[trackCount++], &base.systems[3], kBaseSystems, kBsLrs, sizeof(kBsLrs) / sizeof(kBsLrs[0]), 3, 10, 10);
    BuildTrackLadder(tracks[trackCount++], &base.systems[4], kBaseSystems, kBsExt, sizeof(kBsExt) / sizeof(kBsExt[0]), 5, 11, 11, true);

    RunUpgradeTracks(tracks, trackCount, approxTierCredits);
}

void ApplySquadFactionSkin(PlayerFleetConfig& cfg, const char* factionKey) {
    if (!factionKey || !factionKey[0]) return;
    cfg.base.hullVariant = FindBaseVariantByFaction(factionKey);
    for (size_t p = 0; p < kMaxPilotSlots; ++p) {
        cfg.pilots[p].skinIdx = FindHullSkinByFaction(cfg.pilots[p].hullIdx, factionKey);
    }
}

void ApplySquadPilotVariant(PlayerFleetConfig& cfg, uint8_t variant) {
    const uint8_t want = variant ? 1u : 0u;
    const PilotSpec& basePilot = GetBasePilotSpecSafe(cfg.base.pilotIdx);
    cfg.base.pilotVariant = (want && PilotHasAltVariant(basePilot.xmlName)) ? 1u : 0u;
    for (size_t p = 0; p < kMaxPilotSlots; ++p) {
        const PilotSpec& fp = GetFighterPilotSpecSafe(cfg.pilots[p].pilotIdx);
        cfg.pilots[p].pilotVariant = (want && PilotHasAltVariant(fp.xmlName)) ? 1u : 0u;
    }
}

PlayerFleetConfig MakeStarterFleet(uint32_t budgetCredits, bool isClientDefault) {
    PlayerFleetConfig cfg{};
    // Keep BasePilot so MpHooks resolves faction-specific Mothership portraits/icons.
    cfg.base.pilotIdx = FindPilotIdx(kBasePilots, "BasePilot");
    cfg.base.hullVariant = isClientDefault ? 1u : 0u;

    static constexpr const char* kStarterPilots[kMaxPilotSlots] = {
        "Hero", "Ace", "Corsair", "Phantom", "Viper", "Astra"
    };

    // Role-matched hulls per budget tier (Hero, Ace, Corsair, Phantom, Viper, Astra):
    static constexpr const char* kTier0Hulls[kMaxPilotSlots] = {
        "Naginata_pl0", "Yari_pl0", "Hammerhead_pl0",
        "Hatchet_pl0", "Yari_pl0", "Hatchet_pl0"
    };
    static constexpr const char* kTier1Hulls[kMaxPilotSlots] = {
        "Excalibur_pl0", "Cleaner_pl0", "Bident_pl0",
        "TieFly_pl0", "TieFly_pl0", "Hatchet_pl0"
    };
    static constexpr const char* kTier2Hulls[kMaxPilotSlots] = {
        "Excalibur_wolf0", "Cleaner_pl0", "Bident_pl0",
        "EvilEye_pl0", "Raptor_pl0", "Raptor_pl0"
    };
    static constexpr const char* kTier3Hulls[kMaxPilotSlots] = {
        "Tiger_pl0", "Tiger_pl0", "Hrimturs_pl0",
        "Trident_pl0", "EvilEye_pl0", "EvilEye_pl0"
    };
    static constexpr const char* kTier4Hulls[kMaxPilotSlots] = {
        "Wyvern_pl0", "Gunslinger_pl0", "Hrimturs_pl0",
        "Trident_pl0", "Tiger_pl0", "Trident_pl0"
    };
    static constexpr const char* kTier5Hulls[kMaxPilotSlots] = {
        "Wyvern_pl0", "Gunslinger_pl0", "Hrimturs_pl0",
        "Trident_pl0", "Wyvern_pl0", "Trident_pl0"
    };

    const char* const* hulls = kTier0Hulls;
    if (budgetCredits >= 2400000u) {
        hulls = kTier5Hulls;
    } else if (budgetCredits >= 1400000u) {
        hulls = kTier4Hulls;
    } else if (budgetCredits >= 600000u) {
        hulls = kTier3Hulls;
    } else if (budgetCredits >= 350000u) {
        hulls = kTier2Hulls;
    } else if (budgetCredits >= 180000u) {
        hulls = kTier1Hulls;
    }

    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        PilotSlotLoadout& s = cfg.pilots[i];
        s.active = 1u;
        s.pilotIdx = FindPilotIdx(kFighterPilots, kStarterPilots[i]);
        s.hullIdx = FindHullIdx(kHulls, hulls[i]);
    }

    const uint32_t fixedCost = ComputeFleetCost(cfg);
    const uint32_t equipPool = (budgetCredits > fixedCost) ? (budgetCredits - fixedCost) : 0u;

    static constexpr uint32_t kBaseDemandWeight = 20u;
    uint32_t pilotWeights[kMaxPilotSlots] = {};
    uint32_t totalWeight = kBaseDemandWeight;
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        pilotWeights[i] = ComputeUnitDemandWeight(cfg.pilots[i]);
        totalWeight += pilotWeights[i];
    }

    if (equipPool > 0u && totalWeight > 0u) {
        const uint32_t baseShare = static_cast<uint32_t>(
            (static_cast<uint64_t>(equipPool) * kBaseDemandWeight) / totalWeight);
        AutoEquipBaseLoadout(cfg.base, baseShare);

        for (size_t i = 0; i < kMaxPilotSlots; ++i) {
            const uint32_t fleetCur = ComputeFleetCost(cfg);
            if (fleetCur >= budgetCredits) break;
            const uint32_t cap = budgetCredits - fleetCur;
            const uint32_t share = static_cast<uint32_t>(
                (static_cast<uint64_t>(equipPool) * pilotWeights[i]) / totalWeight);
            AutoEquipPilotSlot(cfg.pilots[i], std::min(share, cap));
        }

        // Progressive redistribution passes so unspent pool from lighter hulls upgrades Base & heavy hitters.
        static constexpr uint32_t kPassPct[] = { 35u, 60u, 100u, 100u };
        for (size_t pass = 0; pass < sizeof(kPassPct) / sizeof(kPassPct[0]); ++pass) {
            const uint32_t fleetBefore = ComputeFleetCost(cfg);
            if (fleetBefore >= budgetCredits) break;
            bool improved = false;

            auto tryBoostPilot = [&](size_t i) {
                const uint32_t curFleet = ComputeFleetCost(cfg);
                if (curFleet >= budgetCredits) return;
                const uint32_t avail = budgetCredits - curFleet;
                const uint32_t curMods = ComputePilotModulesCost(cfg.pilots[i]);
                uint32_t bonus = avail;
                if (pass < 3) {
                    const uint32_t weighted = static_cast<uint32_t>(
                        (static_cast<uint64_t>(avail) * pilotWeights[i] * 2u) / totalWeight);
                    bonus = std::max<uint32_t>(1u, (weighted * kPassPct[pass]) / 100u);
                }
                const uint32_t tryBudget = curMods + std::min(bonus, avail);
                PilotSlotLoadout cand = cfg.pilots[i];
                AutoEquipPilotSlot(cand, tryBudget);
                if (ComputePilotModulesCost(cand) > curMods &&
                    curFleet - curMods + ComputePilotModulesCost(cand) <= budgetCredits) {
                    cfg.pilots[i] = cand;
                    improved = true;
                }
            };

            auto tryBoostBase = [&]() {
                const uint32_t curFleet = ComputeFleetCost(cfg);
                if (curFleet >= budgetCredits) return;
                const uint32_t avail = budgetCredits - curFleet;
                const uint32_t curMods = ComputeBaseModulesCost(cfg.base);
                uint32_t bonus = avail;
                if (pass < 3) {
                    const uint32_t weighted = static_cast<uint32_t>(
                        (static_cast<uint64_t>(avail) * kBaseDemandWeight * 2u) / totalWeight);
                    bonus = std::max<uint32_t>(1u, (weighted * kPassPct[pass]) / 100u);
                }
                const uint32_t tryBudget = curMods + std::min(bonus, avail);
                BaseLoadout cand = cfg.base;
                AutoEquipBaseLoadout(cand, tryBudget);
                if (ComputeBaseModulesCost(cand) > curMods &&
                    curFleet - curMods + ComputeBaseModulesCost(cand) <= budgetCredits) {
                    cfg.base = cand;
                    improved = true;
                }
            };

            for (size_t i = 0; i < kMaxPilotSlots; ++i) tryBoostPilot(i);
            tryBoostBase();

            if (!improved && pass == 3) break;
        }
    }

    if (isClientDefault) {
        ApplySquadFactionSkin(cfg, "tri");
        ApplySquadPilotVariant(cfg, 1u);
    }

    SanitizeFleetConfig(cfg);
    // Safety trim if custom low budget is very tight:
    // 1) Strip fighter modules first so all 7 heroes stay in the roster.
    for (size_t i = kMaxPilotSlots; i-- > 0 && ComputeFleetCost(cfg) > budgetCredits;) {
        if (cfg.pilots[i].active) {
            StripPilotModules(cfg.pilots[i]);
        }
    }
    // 2) Strip base modules before removing any pilot.
    if (ComputeFleetCost(cfg) > budgetCredits) {
        StripBaseModules(cfg.base);
    }
    // 3) Only if still over budget, deactivate slots from the end and finally reset base pilot.
    for (size_t i = kMaxPilotSlots; i-- > 0 && ComputeFleetCost(cfg) > budgetCredits;) {
        if (cfg.pilots[i].active) {
            cfg.pilots[i].active = 0u;
        }
    }
    if (ComputeFleetCost(cfg) > budgetCredits) {
        cfg.base.pilotIdx = 0;
    }
    return cfg;
}

uint32_t LookupSalvageCreditValue(const char* xmlName) {
    if (!xmlName || !xmlName[0]) return 1500u;

    auto ieq = [](const char* a, const char* b) -> bool {
        if (!a || !b) return false;
        while (*a && *b) {
            char ca = (*a >= 'A' && *a <= 'Z') ? static_cast<char>(*a - 'A' + 'a') : *a;
            char cb = (*b >= 'A' && *b <= 'Z') ? static_cast<char>(*b - 'A' + 'a') : *b;
            if (ca != cb) return false;
            ++a;
            ++b;
        }
        return *a == '\0' && *b == '\0';
    };

    auto scanTable = [&](const ModuleSpec* tbl, size_t cnt, uint32_t& outCost) -> bool {
        for (size_t i = 1; i < cnt; ++i) {
            if (ieq(tbl[i].xmlName, xmlName)) {
                outCost = std::max(500u, tbl[i].cost);
                return true;
            }
        }
        return false;
    };

    size_t cnt = 0;
    uint32_t cost = 0;
    const ModuleSpec* tbl = nullptr;
    tbl = GetBigGunCatalog(cnt);        if (scanTable(tbl, cnt, cost)) return cost;
    tbl = GetSmallGunCatalog(cnt);      if (scanTable(tbl, cnt, cost)) return cost;
    tbl = GetRocketCatalog(cnt);        if (scanTable(tbl, cnt, cost)) return cost;
    tbl = GetTurretCatalog(cnt);        if (scanTable(tbl, cnt, cost)) return cost;
    tbl = GetFighterSystemCatalog(cnt); if (scanTable(tbl, cnt, cost)) return cost;
    tbl = GetBaseSystemCatalog(cnt);    if (scanTable(tbl, cnt, cost)) return cost;

    if (ieq(xmlName, "rescuePod")) return 1500u;
    return 2500u;
}

} // namespace swmp
