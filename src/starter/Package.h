#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swmp::starter {

struct PackageRules {
    std::vector<std::string> required;
    std::string              userFile;
};

bool InstallPackage(const std::vector<uint8_t>& zipBytes, const std::string& targetDir, const PackageRules& rules,
                    std::string& error);
void RemoveReplacedFiles(const std::string& targetDir);

}
