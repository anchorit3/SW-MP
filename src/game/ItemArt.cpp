#include "ItemArt.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace swmp::art {

namespace {

using fleet::Field;

constexpr ShipSheet kSheets[] = {
    {"Brigand_pl0", "ships01", 0, 700, 70, 135, 2,
     {{Field::BigGun, 419, 48}, {Field::System, 11, 248}}},
    {"Hatchet_pl0", "ships01", 3, 700, 70, 135, 5,
     {{Field::SmallGun, 11, 48}, {Field::SmallGun, 419, 48}, {Field::System, 11, 148}, {Field::System, 419, 148}, {Field::System, 11, 248}}},
    {"Hammerhead_pl0", "ships01", 2, 600, 60, 135, 5,
     {{Field::SmallGun, 11, 48}, {Field::SmallGun, 419, 48}, {Field::Rocket, 11, 148}, {Field::Rocket, 419, 148}, {Field::System, 11, 248}}},
    {"Yari_pl0", "ships01", 5, 800, 80, 135, 2,
     {{Field::BigGun, 419, 48}, {Field::System, 11, 248}}},
    {"Naginata_pl0", "ships01", 4, 700, 60, 135, 5,
     {{Field::Rocket, 11, 48}, {Field::Rocket, 419, 48}, {Field::SmallGun, 11, 148}, {Field::SmallGun, 419, 148}, {Field::System, 11, 248}}},
    {"Excalibur_pl0", "ships01", 1, 750, 80, 135, 5,
     {{Field::BigGun, 11, 48}, {Field::Rocket, 11, 148}, {Field::Rocket, 419, 148}, {Field::System, 11, 248}, {Field::System, 419, 248}}},
    {"TieFly_pl0", "ships02", 4, 950, 120, 135, 5,
     {{Field::SmallGun, 11, 48}, {Field::SmallGun, 419, 48}, {Field::Rocket, 11, 148}, {Field::System, 11, 248}, {Field::System, 419, 248}}},
    {"Stormcrow_pl0", "ships02", 3, 900, 110, 135, 4,
     {{Field::System, 11, 148}, {Field::System, 419, 148}, {Field::BigGun, 11, 248}, {Field::Rocket, 419, 248}}},
    {"Raptor_pl0", "ships02", 2, 850, 90, 135, 7,
     {{Field::SmallGun, 11, 3}, {Field::SmallGun, 419, 3}, {Field::SmallGun, 11, 87}, {Field::SmallGun, 419, 87}, {Field::System, 11, 171}, {Field::System, 419, 171}, {Field::System, 11, 255}}},
    {"Cleaner_pl0", "ships02", 1, 800, 90, 135, 4,
     {{Field::BigGun, 11, 48}, {Field::BigGun, 419, 48}, {Field::System, 11, 248}, {Field::System, 419, 248}}},
    {"Bident_pl0", "ships02", 0, 750, 70, 135, 8,
     {{Field::SmallGun, 11, 3}, {Field::SmallGun, 419, 3}, {Field::System, 11, 87}, {Field::System, 419, 87}, {Field::Rocket, 11, 171}, {Field::Rocket, 419, 171}, {Field::Rocket, 11, 255}, {Field::Rocket, 419, 255}}},
    {"Excalibur_wolf0", "ships01", 1, 850, 80, 135, 5,
     {{Field::BigGun, 11, 48}, {Field::Rocket, 11, 148}, {Field::Rocket, 419, 148}, {Field::System, 11, 248}, {Field::System, 419, 248}}},
    {"EvilEye_pl0", "ships03", 0, 1000, 120, 135, 5,
     {{Field::Rocket, 11, 30}, {Field::System, 11, 139}, {Field::BigGun, 11, 248}, {Field::System, 419, 30}, {Field::System, 419, 248}}},
    {"Tiger_pl0", "ships03", 3, 900, 100, 135, 5,
     {{Field::System, 11, 30}, {Field::System, 11, 248}, {Field::System, 121, 248}, {Field::BigGun, 419, 30}, {Field::BigGun, 419, 248}}},
    {"Trident_pl0", "ships03", 4, 900, 90, 135, 8,
     {{Field::SmallGun, 11, 4}, {Field::SmallGun, 11, 126}, {Field::SmallGun, 11, 248}, {Field::System, 111, 4}, {Field::System, 111, 248}, {Field::System, 419, 4}, {Field::Rocket, 419, 126}, {Field::System, 419, 248}}},
    {"Hrimturs_pl0", "ships03", 2, 850, 80, 135, 7,
     {{Field::System, 11, 44}, {Field::SmallGun, 11, 228}, {Field::Rocket, 121, 44}, {Field::Rocket, 121, 228}, {Field::Rocket, 419, 4}, {Field::System, 419, 126}, {Field::Rocket, 419, 248}}},
    {"Wyvern_pl0", "ships03", 5, 1100, 130, 135, 4,
     {{Field::System, 419, 48}, {Field::BigGun, 11, 148}, {Field::BigGun, 419, 148}, {Field::System, 11, 248}}},
    {"Gunslinger_pl0", "ships03", 1, 950, 100, 135, 5,
     {{Field::BigGun, 11, 30}, {Field::BigGun, 11, 139}, {Field::BigGun, 11, 248}, {Field::System, 419, 30}, {Field::System, 419, 248}}},
    {"Mothership", "ships04", 3, 450, 10, 140, 9,
     {{Field::Turret, 11, 4}, {Field::Turret, 11, 126}, {Field::BaseSystem, 11, 248}, {Field::BaseSystem, 113, 248}, {Field::BaseSystem, 215, 248}, {Field::BaseSystem, 317, 248}, {Field::Turret, 419, 4}, {Field::Turret, 419, 126}, {Field::BaseSystem, 419, 248}}},
};

constexpr const char* kModuleImages[][2] = {
    {"HC1", "BG1_shop"},
    {"HC2", "BG2_shop"},
    {"VC1", "BG3_shop"},
    {"PC1", "BG5_shop"},
    {"LC1", "BG8_shop"},
    {"VC2", "BG4_shop"},
    {"LC2", "BG7_shop"},
    {"PLC1", "BG10_shop"},
    {"RG1", "BG9_shop"},
    {"PC2", "BG6_shop"},
    {"PLC2", "BG11_shop"},
    {"CG1", "Chain01"},
    {"CG2", "Chain02"},
    {"AC1", "AC01"},
    {"AC2", "AC02"},
    {"BSL1", "B_SGun"},
    {"ASG", "AG_shop"},
    {"AC3", "AC03"},
    {"MM", "missile_mini"},
    {"DF", "missile_DF"},
    {"SRM1", "missile_SRM1"},
    {"SRM2", "missile_SRM2"},
    {"LRM1", "missile_LRM1"},
    {"LRM2", "missile_LRM2"},
    {"SRM3", "missile_SRM3"},
    {"T1", "missile_Torpedo1"},
    {"LRM3", "missile_LRM3"},
    {"T2", "missile_Torpedo2"},
    {"MIRV1", "missile_MIRV1"},
    {"MIRV2", "missile_MIRV2"},
    {"Turret_BG1", "Turret02 BG1"},
    {"Turret_BG2", "Turret02 BG2"},
    {"Turret_BG3", "Turret02 BG3"},
    {"Turret_BG5", "En_Turret_BG5"},
    {"Turret_BG7", "En_Turret_BG8"},
    {"Turret_AG", "En_Turret_BG11"},
    {"Turret_Repair", "Turret_db"},
    {"Turret_BG4", "Turret02 BG4"},
    {"Turret_BG8", "En_Turret_BG7"},
    {"Turret_BG10", "En_Turret_BG10"},
    {"Turret_BG9", "Turret02 BG9"},
    {"Turret_BG6", "En_Turret_BG6"},
    {"ECM1", "ECM01"},
    {"LRS1", "Sensors01"},
    {"WBoost1", "WCooler01"},
    {"ECM2", "ECM02"},
    {"Stealth1", "Stealth01"},
    {"ShAmp1", "ShieldGen01"},
    {"EngAmp1", "Engine_Boost01"},
    {"AMS1", "Active_ECM01"},
    {"RBot1", "Repair03"},
    {"LRS2", "Sensors02"},
    {"ECM3", "ECM03"},
    {"WBoost2", "WCooler02"},
    {"LRRNB1", "Active_Repair01"},
    {"Stealth2", "Stealth02"},
    {"EngAmp2", "Engine_Boost02"},
    {"ShAmp2", "ShieldGen02"},
    {"RBot2", "Repair04"},
    {"AMS2", "Active_ECM02"},
    {"LRS3", "Sensors03"},
    {"LRRNB2", "Active_Repair02"},
    {"EngAmp3", "Engine_Boost03"},
    {"ECM4", "ECM04"},
    {"ShAmp3", "ShieldGen03"},
    {"LRS4", "Sensors04"},
    {"ALS1", "AntiLaser"},
    {"BS_LRS1", "Mothership Sensors 01"},
    {"BS_ECM1", "Mothership ECM 01"},
    {"BS_LRS2", "Mothership Sensors 02"},
    {"BS_RBot1", "Mothership Repair 01"},
    {"BS_ShAmp1", "Mothership Shield Gen 0"},
    {"BS_ECM2", "Mothership ECM 02"},
    {"BS_ShAmp2", "Mothership Shield Gen 01"},
    {"BS_RBot2", "Mothership Repair 02"},
    {"BS_LRS3", "Mothership Sensors 03"},
    {"BS_ECM3", "Mothership ECM 03"},
    {"BS_RBot3", "Mothership Repair 03"},
    {"BS_ShAmp3", "Mothership Shield Gen 02"},
};

constexpr const char* kFactionImages[][2] = {
    {"pl", "player"}, {"lan", "player"}, {"tri", "triada"}, {"pir", "pirate"},  {"pat", "patrol"},
    {"ino", "inoco"}, {"uss", "uss"},    {"nav", "military"}, {"wolf", "wolf"},
};

constexpr const char* kImageExceptions[][2] = {
    {"Wyvern_pl0", "wyvern_icon"},
    {"Naginata_pir0", "naginata_pirat"},
    {"Raptor_nav0", "Raptor_patrol"},
    {"Hrimturs_nav0", "Hrimturs_player"},
};

template <size_t N>
const char* Lookup(const char* const (&table)[N][2], const std::string& key) {
    for (const auto& entry : table) {
        if (key == entry[0]) return entry[1];
    }
    return nullptr;
}

template <typename Entry, size_t N>
const Entry* FindByName(const Entry (&table)[N], const char* Entry::*name, const std::string& key) {
    const auto* found = std::find_if(std::begin(table), std::end(table),
                                     [&](const Entry& entry) { return key == entry.*name; });
    return found == std::end(table) ? nullptr : found;
}

}

const ShipSheet* FindShipSheet(const std::string& hullXml) {
    return FindByName(kSheets, &ShipSheet::hullXml, hullXml);
}

std::string ModuleImage(const std::string& moduleXml) {
    const char* image = Lookup(kModuleImages, moduleXml);
    return image ? image : "";
}

std::string HullImage(const std::string& skinXml) {
    if (const char* exception = Lookup(kImageExceptions, skinXml)) return exception;
    const size_t separator = skinXml.rfind('_');
    if (separator == std::string::npos) return {};
    std::string faction = skinXml.substr(separator + 1);
    if (!faction.empty() && faction.back() == '0') faction.pop_back();
    const char* image = Lookup(kFactionImages, faction);
    return image ? skinXml.substr(0, separator + 1) + image : std::string();
}

std::string BaseImage(const std::string& baseXml) {
    const size_t separator = baseXml.rfind('_');
    if (separator == std::string::npos) return "mothership_icon";
    std::string faction = baseXml.substr(separator + 1);
    if (!faction.empty()) faction[0] = static_cast<char>(faction[0] - 'a' + 'A');
    return "MP_Mship_" + faction;
}

}
