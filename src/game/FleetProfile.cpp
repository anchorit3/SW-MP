#include "FleetProfile.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <locale>
#include <sstream>

namespace swmp {

namespace {

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string SanitizeToken(std::string s) {
    for (char& ch : s) {
        if (ch == '\r' || ch == '\n' || ch == '|' || ch == ',') {
            ch = '_';
        }
    }
    return Trim(s);
}

std::string JoinCsv(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        const std::string tok = SanitizeToken(items[i]);
        if (tok.empty()) continue;
        if (!out.empty()) out.push_back(',');
        out += tok;
    }
    return out;
}

std::vector<std::string> SplitCsv(const std::string& s) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t comma = s.find(',', pos);
        const std::string part = Trim(comma == std::string::npos ? s.substr(pos) : s.substr(pos, comma - pos));
        if (!part.empty()) {
            out.push_back(part);
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

std::string FormatFloatClassic(float v) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << v;
    return oss.str();
}

bool ParseFloatClassic(const std::string& s, float& outVal) {
    std::istringstream iss(s);
    iss.imbue(std::locale::classic());
    float tmp = 0.0f;
    if (!(iss >> tmp)) return false;
    outVal = tmp;
    return true;
}

bool ParseInt32(const std::string& s, int32_t& outVal) {
    try {
        size_t idx = 0;
        const long v = std::stol(s, &idx, 10);
        if (idx == 0) return false;
        outVal = static_cast<int32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

bool ParseUint32(const std::string& s, uint32_t& outVal) {
    try {
        size_t idx = 0;
        const unsigned long v = std::stoul(s, &idx, 10);
        if (idx == 0) return false;
        outVal = static_cast<uint32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

bool ParseBool(const std::string& s) {
    std::string low = Trim(s);
    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return (low == "1" || low == "true" || low == "yes");
}

bool ParseInventoryLine(const std::string& val, FleetInventoryItem& outItem) {
    const size_t p1 = val.find('|');
    if (p1 == std::string::npos) return false;
    const size_t p2 = val.find('|', p1 + 1);
    const std::string name = Trim(val.substr(0, p1));
    if (name.empty()) return false;

    const std::string countStr = Trim(p2 == std::string::npos ? val.substr(p1 + 1) : val.substr(p1 + 1, p2 - (p1 + 1)));
    int32_t count = 1;
    if (!ParseInt32(countStr, count) || count <= 0) {
        return false;
    }

    bool isShip = false;
    if (p2 != std::string::npos) {
        std::string kind = Trim(val.substr(p2 + 1));
        for (char& ch : kind) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        isShip = (kind == "ship" || kind == "1");
    }

    outItem.name = name;
    outItem.count = count;
    outItem.isShip = isShip;
    return true;
}

void WriteInventorySection(std::ostringstream& oss, const char* header, const std::vector<FleetInventoryItem>& items) {
    oss << "[" << header << "]\n";
    for (const auto& item : items) {
        if (item.name.empty() || item.count <= 0) continue;
        oss << "item=" << SanitizeToken(item.name) << "|" << item.count << "|" << (item.isShip ? "ship" : "mod") << "\n";
    }
    oss << "\n";
}

} // namespace

std::string SerializeFleetProfile(const FleetProfile& profile) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    oss << "[Meta]\n";
    oss << "schema=" << profile.schemaVersion << "\n";
    oss << "revision=" << profile.revision << "\n";
    oss << "credits=" << profile.credits << "\n\n";

    oss << "[Mothership]\n";
    oss << "hull=" << SanitizeToken(profile.mothershipHull) << "\n";
    oss << "modules=" << JoinCsv(profile.mothershipModules) << "\n\n";

    WriteInventorySection(oss, "Cargo", profile.mothershipCargo);
    WriteInventorySection(oss, "PortStorage", profile.portStorage);

    for (size_t i = 0; i < profile.pilots.size(); ++i) {
        const auto& p = profile.pilots[i];
        oss << "[Pilot." << i << "]\n";
        oss << "id=" << SanitizeToken(p.pilotId) << "\n";
        oss << "hull=" << SanitizeToken(p.shipHull) << "\n";
        oss << "mothership=" << (p.isMothershipPilot ? 1 : 0) << "\n";
        oss << "docked=" << (p.docked ? 1 : 0) << "\n";
        oss << "dead=" << (p.dead ? 1 : 0) << "\n";
        oss << "xp=" << FormatFloatClassic(p.experience) << "\n";
        oss << "modules=" << JoinCsv(p.mountedModules) << "\n";
        oss << "passive_perks=" << JoinCsv(p.passivePerks) << "\n";
        oss << "active_perks=" << JoinCsv(p.activePerks) << "\n\n";
    }

    return oss.str();
}

bool DeserializeFleetProfile(const std::string& text, FleetProfile& outProfile) {
    FleetProfile parsed{};
    bool sawMeta = false;
    std::string section;
    FleetPilotProfile* activePilot = nullptr;

    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            section = Trim(trimmed.substr(1, trimmed.size() - 2));
            if (section == "Meta") {
                sawMeta = true;
                activePilot = nullptr;
            } else if (section.rfind("Pilot.", 0) == 0) {
                parsed.pilots.emplace_back();
                activePilot = &parsed.pilots.back();
            } else {
                activePilot = nullptr;
            }
            continue;
        }

        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = Trim(trimmed.substr(0, eq));
        const std::string val = Trim(trimmed.substr(eq + 1));

        if (section == "Meta") {
            if (key == "schema") ParseUint32(val, parsed.schemaVersion);
            else if (key == "revision") ParseUint32(val, parsed.revision);
            else if (key == "credits") ParseInt32(val, parsed.credits);
        } else if (section == "Mothership") {
            if (key == "hull") parsed.mothershipHull = val;
            else if (key == "modules") parsed.mothershipModules = SplitCsv(val);
        } else if (section == "Cargo" && key == "item") {
            FleetInventoryItem item{};
            if (ParseInventoryLine(val, item)) {
                parsed.mothershipCargo.push_back(std::move(item));
            }
        } else if (section == "PortStorage" && key == "item") {
            FleetInventoryItem item{};
            if (ParseInventoryLine(val, item)) {
                parsed.portStorage.push_back(std::move(item));
            }
        } else if (activePilot != nullptr) {
            if (key == "id") activePilot->pilotId = val;
            else if (key == "hull") activePilot->shipHull = val;
            else if (key == "mothership") activePilot->isMothershipPilot = ParseBool(val);
            else if (key == "docked") activePilot->docked = ParseBool(val);
            else if (key == "dead") activePilot->dead = ParseBool(val);
            else if (key == "xp") ParseFloatClassic(val, activePilot->experience);
            else if (key == "modules") activePilot->mountedModules = SplitCsv(val);
            else if (key == "passive_perks") activePilot->passivePerks = SplitCsv(val);
            else if (key == "active_perks") activePilot->activePerks = SplitCsv(val);
        }
    }

    if (!sawMeta || parsed.schemaVersion == 0) {
        return false;
    }

    // Drop trailing/empty unnamed pilot entries if any malformed section appeared
    parsed.pilots.erase(
        std::remove_if(parsed.pilots.begin(), parsed.pilots.end(),
                       [](const FleetPilotProfile& p) { return p.pilotId.empty(); }),
        parsed.pilots.end());

    outProfile = std::move(parsed);
    return true;
}

bool SaveFleetProfileToFile(const std::wstring& path, const FleetProfile& profile) {
    if (path.empty()) return false;
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    const std::string data = SerializeFleetProfile(profile);
    const size_t written = std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    return written == data.size();
}

bool LoadFleetProfileFromFile(const std::wstring& path, FleetProfile& outProfile) {
    if (path.empty()) return false;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    std::string data;
    char buf[4096];
    while (true) {
        const size_t n = std::fread(buf, 1, sizeof(buf), f);
        if (n > 0) data.append(buf, n);
        if (n < sizeof(buf)) break;
    }
    std::fclose(f);
    return DeserializeFleetProfile(data, outProfile);
}

} // namespace swmp
