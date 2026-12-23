#pragma once

#include <string>

namespace swmp::starter {

struct SyncResult {
    bool sourceFound = false;
    int copied = 0;
    int failed = 0;
};

SyncResult SyncModData(const std::string& sourceDir, const std::string& gameDataDir);

}
