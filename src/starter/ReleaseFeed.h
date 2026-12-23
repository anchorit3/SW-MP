#pragma once

#include <optional>
#include <string>

namespace swmp::starter {

struct Release {
    std::string tag;
    std::string zipUrl;
};

std::optional<Release> ParseRelease(const std::string& json);
bool IsNewer(const std::string& candidate, const std::string& installed);

}
