#include "ReleaseFeed.h"

#include <array>
#include <cstdio>

namespace swmp::starter {

namespace {

using Version = std::array<unsigned, 3>;

std::optional<Version> ParseVersion(const std::string& text) {
    Version version{};
    const char* digits = text.c_str() + (!text.empty() && (text[0] == 'v' || text[0] == 'V') ? 1 : 0);
    if (std::sscanf(digits, "%u.%u.%u", &version[0], &version[1], &version[2]) != 3) return std::nullopt;
    return version;
}

std::string NextString(const std::string& json, const std::string& key, size_t& position) {
    const std::string quoted = "\"" + key + "\"";
    const size_t found = json.find(quoted, position);
    position = std::string::npos;
    if (found == std::string::npos) return {};
    const size_t open = json.find('"', found + quoted.size());
    if (open == std::string::npos) return {};
    std::string value;
    for (size_t i = open + 1; i < json.size(); ++i) {
        if (json[i] == '"') {
            position = i + 1;
            return value;
        }
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        value += json[i];
    }
    return {};
}

bool EndsWith(const std::string& text, const std::string& ending) {
    return text.size() >= ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
}

}

std::optional<Release> ParseRelease(const std::string& json) {
    Release release;
    size_t position = 0;
    release.tag = NextString(json, "tag_name", position);
    position = 0;
    while (position != std::string::npos) {
        const std::string url = NextString(json, "browser_download_url", position);
        if (!EndsWith(url, ".zip")) continue;
        release.zipUrl = url;
        break;
    }
    if (!ParseVersion(release.tag) || release.zipUrl.empty()) return std::nullopt;
    return release;
}

bool IsNewer(const std::string& candidate, const std::string& installed) {
    const auto offered = ParseVersion(candidate);
    const auto current = ParseVersion(installed);
    return offered && current && *offered > *current;
}

}
