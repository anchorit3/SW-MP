#include "LobbyProfile.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace swmp {

namespace {

constexpr const char* kProfileSection = "Profile";
constexpr const char* kFleetSection = "Fleet";
constexpr size_t kMaxNameLength = 24;
constexpr size_t kMaxIpLength = 40;
constexpr uint32_t kMinPort = 1024;
constexpr uint32_t kMaxPort = 65535;

static_assert(sizeof(BaseLoadout) == 12 && sizeof(PilotSlotLoadout) == 21,
              "Loadouts are stored as one CSV value per byte");

std::string PilotKey(size_t slot) {
    return "Pilot" + std::to_string(slot);
}

template <typename Loadout>
std::string ToCsv(const Loadout& loadout) {
    uint8_t bytes[sizeof(Loadout)];
    std::memcpy(bytes, &loadout, sizeof(bytes));
    std::string csv;
    for (uint8_t byte : bytes) {
        if (!csv.empty()) csv += ',';
        csv += std::to_string(byte);
    }
    return csv;
}

template <typename Loadout>
bool FromCsv(const std::string& csv, Loadout& loadout) {
    uint8_t bytes[sizeof(Loadout)] = {};
    size_t count = 0;
    std::stringstream stream(csv);
    std::string token;
    while (std::getline(stream, token, ',')) {
        char* end = nullptr;
        const unsigned long value = std::strtoul(token.c_str(), &end, 10);
        if (end == token.c_str() || value > 255 || count == sizeof(bytes)) return false;
        bytes[count++] = static_cast<uint8_t>(value);
    }
    if (count != sizeof(bytes)) return false;
    std::memcpy(&loadout, bytes, sizeof(bytes));
    return true;
}

std::string StockToText(const fleet::Stock& stock) {
    std::string text;
    for (const fleet::StockItem& item : stock) {
        if (!text.empty()) text += ',';
        text += std::to_string(static_cast<unsigned>(item.field)) + ":" + std::to_string(item.index) + ":" + std::to_string(item.count);
    }
    return text;
}

fleet::Stock StockFromText(const std::string& text) {
    fleet::Stock stock;
    std::stringstream stream(text);
    std::string entry;
    while (std::getline(stream, entry, ',')) {
        unsigned field = 0;
        unsigned index = 0;
        unsigned count = 0;
        if (std::sscanf(entry.c_str(), "%u:%u:%u", &field, &index, &count) != 3) continue;
        if (field > static_cast<unsigned>(fleet::Field::System)) continue;
        fleet::AddToStock(stock, static_cast<fleet::Field>(field), index, count);
    }
    return stock;
}

std::string ReadText(const char* section, const std::string& key, const std::string& iniPath) {
    char buffer[4096] = {};
    GetPrivateProfileStringA(section, key.c_str(), "", buffer, sizeof(buffer), iniPath.c_str());
    return buffer;
}

uint32_t ReadNumber(const char* key, const std::string& iniPath) {
    return GetPrivateProfileIntA(kProfileSection, key, 0, iniPath.c_str());
}

bool WriteText(const char* section, const std::string& key, const std::string& value, const std::string& iniPath) {
    return WritePrivateProfileStringA(section, key.c_str(), value.c_str(), iniPath.c_str()) != 0;
}

bool ReadFleet(const std::string& iniPath, PlayerFleetConfig& fleet) {
    PlayerFleetConfig parsed{};
    if (!FromCsv(ReadText(kFleetSection, "Base", iniPath), parsed.base)) return false;
    for (size_t slot = 0; slot < kMaxPilotSlots; ++slot) {
        if (!FromCsv(ReadText(kFleetSection, PilotKey(slot), iniPath), parsed.pilots[slot])) return false;
    }
    SanitizeFleetConfig(parsed);
    fleet = parsed;
    return true;
}

}

bool LoadLobbyProfile(const std::string& iniPath, LobbyProfile& profile) {
    if (GetFileAttributesA(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    const std::string name = ReadText(kProfileSection, "PlayerName", iniPath).substr(0, kMaxNameLength);
    if (!name.empty()) profile.playerName = name;
    const std::string ip = ReadText(kProfileSection, "TargetIp", iniPath).substr(0, kMaxIpLength);
    if (!ip.empty()) profile.targetIp = ip;
    const uint32_t port = ReadNumber("Port", iniPath);
    if (port >= kMinPort && port <= kMaxPort) profile.port = static_cast<uint16_t>(port);
    const uint32_t budget = ReadNumber("BudgetCredits", iniPath);
    if (budget >= kMinBudgetCredits && budget <= kMaxBudgetCredits) profile.budgetCredits = budget;
    const uint32_t rawMode = ReadNumber("CustomMode", iniPath);
    profile.mode = rawMode == 2 ? ArenaPreset::CoopCampaign
                 : rawMode == 1 ? ArenaPreset::DuelCustomHangar
                                : ArenaPreset::CoopCustomHangar;
    profile.hasCustomFleet = ReadNumber("FleetSaved", iniPath) == 1 && ReadFleet(iniPath, profile.holdings.fleet);
    if (profile.hasCustomFleet) profile.holdings.stock = StockFromText(ReadText(kFleetSection, "Stock", iniPath));
    if (profile.hasCustomFleet) profile.holdings.saleLosses = (std::min)(ReadNumber("SaleLosses", iniPath), kMaxBudgetCredits);
    return true;
}

bool SaveLobbyProfile(const std::string& iniPath, const LobbyProfile& profile) {
    bool ok = WriteText(kProfileSection, "PlayerName", profile.playerName, iniPath);
    ok &= WriteText(kProfileSection, "TargetIp", profile.targetIp, iniPath);
    ok &= WriteText(kProfileSection, "Port", std::to_string(profile.port), iniPath);
    const char* modeText = profile.mode == ArenaPreset::CoopCampaign     ? "2"
                         : profile.mode == ArenaPreset::DuelCustomHangar ? "1"
                                                                         : "0";
    ok &= WriteText(kProfileSection, "CustomMode", modeText, iniPath);
    ok &= WriteText(kProfileSection, "BudgetCredits", std::to_string(profile.budgetCredits), iniPath);
    ok &= WriteText(kProfileSection, "FleetSaved", profile.hasCustomFleet ? "1" : "0", iniPath);
    if (!profile.hasCustomFleet) return ok;

    ok &= WriteText(kFleetSection, "Base", ToCsv(profile.holdings.fleet.base), iniPath);
    for (size_t slot = 0; slot < kMaxPilotSlots; ++slot) {
        ok &= WriteText(kFleetSection, PilotKey(slot), ToCsv(profile.holdings.fleet.pilots[slot]), iniPath);
    }
    ok &= WriteText(kProfileSection, "SaleLosses", std::to_string(profile.holdings.saleLosses), iniPath);
    ok &= WriteText(kFleetSection, "Stock", StockToText(profile.holdings.stock), iniPath);
    return ok;
}

}
