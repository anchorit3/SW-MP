#include "ModData.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace swmp::starter {

namespace fs = std::filesystem;

namespace {

bool HaveSameBytes(const fs::path& first, const fs::path& second) {
    std::ifstream a(first, std::ios::binary);
    std::ifstream b(second, std::ios::binary);
    using Bytes = std::istreambuf_iterator<char>;
    return a && b && std::equal(Bytes(a), Bytes(), Bytes(b), Bytes());
}

bool NeedsCopy(const fs::path& source, const fs::path& target) {
    std::error_code ec;
    if (!fs::exists(target, ec)) return true;
    const auto sourceSize = fs::file_size(source, ec);
    if (ec) return true;
    const auto targetSize = fs::file_size(target, ec);
    return ec || sourceSize != targetSize || !HaveSameBytes(source, target);
}

}

SyncResult SyncModData(const std::string& sourceDir, const std::string& gameDataDir) {
    SyncResult result;
    std::error_code ec;
    const fs::path root(sourceDir);
    if (!fs::is_directory(root, ec)) return result;
    result.sourceFound = true;

    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const fs::path relative = fs::relative(it->path(), root, ec);
        if (ec || relative.empty()) continue;

        const fs::path target = fs::path(gameDataDir) / relative;
        if (!NeedsCopy(it->path(), target)) continue;

        fs::create_directories(target.parent_path(), ec);
        if (fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, ec)) {
            ++result.copied;
        } else {
            ++result.failed;
        }
    }
    return result;
}

}
