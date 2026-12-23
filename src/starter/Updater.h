#pragma once

#include <string>

namespace swmp::starter {

struct UpdateReport {
    bool        modReplaced = false;
    std::string error;
};

UpdateReport InstallUpdates(const std::string& gameDir);

}
