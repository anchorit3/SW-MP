#include "Package.h"

#include <Windows.h>
#include <miniz.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>

namespace swmp::starter {

namespace fs = std::filesystem;

namespace {

constexpr const char* kStagedSuffix = ".swmp-new";
constexpr const char* kReplacedSuffix = ".swmp-old";
constexpr const char* kOriginalGameFiles[] = {"starwolves.exe", "data/data.dat"};

struct PackedFile {
    mz_uint     index;
    std::string name;
};

class ZipReader {
public:
    explicit ZipReader(const std::vector<uint8_t>& bytes)
        : m_open(mz_zip_reader_init_mem(&m_zip, bytes.data(), bytes.size(), 0) != 0) {}
    ~ZipReader() {
        if (m_open) mz_zip_reader_end(&m_zip);
    }
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    bool IsOpen() const { return m_open; }
    mz_zip_archive* Get() { return &m_zip; }

private:
    mz_zip_archive m_zip{};
    bool           m_open;
};

std::string Lowercase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

fs::path WithSuffix(fs::path path, const char* suffix) {
    path += suffix;
    return path;
}

bool IsSafeName(const std::string& name) {
    if (name.empty() || name.front() == '/' || name.find(':') != std::string::npos) return false;
    for (const fs::path& part : fs::path(name)) {
        if (part == "..") return false;
    }
    const std::string lower = Lowercase(fs::path(name).lexically_normal().generic_string());
    return std::find(std::begin(kOriginalGameFiles), std::end(kOriginalGameFiles), lower) == std::end(kOriginalGameFiles);
}

bool ListFiles(mz_zip_archive* zip, std::vector<PackedFile>& files) {
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(zip); ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(zip, i, &stat)) return false;
        std::string name = stat.m_filename;
        std::replace(name.begin(), name.end(), '\\', '/');
        if (!name.empty() && name.back() == '/') continue;
        if (!IsSafeName(name)) return false;
        files.push_back({i, name});
    }
    return true;
}

bool Contains(const std::vector<PackedFile>& files, const std::string& name) {
    return std::any_of(files.begin(), files.end(), [&](const PackedFile& file) { return Lowercase(file.name) == name; });
}

bool ExtractTo(mz_zip_archive* zip, mz_uint index, const fs::path& path) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    size_t size = 0;
    const std::unique_ptr<void, decltype(&mz_free)> data(mz_zip_reader_extract_to_heap(zip, index, &size, 0), &mz_free);
    if (!data) return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(data.get()), static_cast<std::streamsize>(size));
    out.close();
    return !out.fail();
}

bool Move(const fs::path& from, const fs::path& to) {
    return MoveFileExA(from.string().c_str(), to.string().c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

bool SwapIn(const fs::path& target) {
    std::error_code ec;
    const fs::path replaced = WithSuffix(target, kReplacedSuffix);
    if (fs::exists(target, ec) && !Move(target, replaced)) return false;
    if (Move(WithSuffix(target, kStagedSuffix), target)) return true;
    if (fs::exists(replaced, ec)) Move(replaced, target);
    return false;
}

void SwapBack(const fs::path& target) {
    std::error_code ec;
    const fs::path replaced = WithSuffix(target, kReplacedSuffix);
    if (fs::exists(replaced, ec)) {
        Move(replaced, target);
    } else {
        fs::remove(target, ec);
    }
}

void RemoveAll(const std::vector<fs::path>& targets, const char* suffix) {
    std::error_code ec;
    for (const fs::path& target : targets) fs::remove(WithSuffix(target, suffix), ec);
}

}

bool InstallPackage(const std::vector<uint8_t>& zipBytes, const std::string& targetDir, const PackageRules& rules,
                    std::string& error) {
    ZipReader zip(zipBytes);
    std::vector<PackedFile> files;
    if (!zip.IsOpen() || !ListFiles(zip.Get(), files)) {
        error = "the downloaded archive is damaged";
        return false;
    }
    for (const std::string& name : rules.required) {
        if (Contains(files, name)) continue;
        error = "the downloaded archive has no " + name;
        return false;
    }

    std::error_code ec;
    std::vector<fs::path> targets;
    for (const PackedFile& file : files) {
        const fs::path target = fs::path(targetDir) / file.name;
        if (Lowercase(file.name) == rules.userFile && fs::exists(target, ec)) continue;
        targets.push_back(target);
        fs::remove(WithSuffix(target, kReplacedSuffix), ec);
        if (ExtractTo(zip.Get(), file.index, WithSuffix(target, kStagedSuffix))) continue;
        RemoveAll(targets, kStagedSuffix);
        error = "could not write " + file.name;
        return false;
    }

    for (size_t i = 0; i < targets.size(); ++i) {
        if (SwapIn(targets[i])) continue;
        error = "could not replace " + targets[i].filename().string();
        while (i-- > 0) SwapBack(targets[i]);
        RemoveAll(targets, kStagedSuffix);
        return false;
    }
    RemoveAll(targets, kReplacedSuffix);
    return true;
}

void RemoveReplacedFiles(const std::string& targetDir) {
    std::error_code ec;
    std::vector<fs::path> leftovers;
    for (const auto& entry : fs::directory_iterator(targetDir, ec)) {
        if (entry.path().extension() == kReplacedSuffix) leftovers.push_back(entry.path());
    }
    for (const fs::path& path : leftovers) fs::remove(path, ec);
}

}
