#include "starter/Package.h"
#include "starter/ReleaseFeed.h"

#include <Windows.h>
#include <miniz.h>

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

using namespace swmp::starter;
namespace fs = std::filesystem;

namespace {

using Contents = std::vector<std::pair<std::string, std::string>>;

const PackageRules kRules{{"sw_mp_starter.exe", "sw_mp.dll"}, "sw_mp.ini"};

std::vector<uint8_t> MakeZip(const Contents& files) {
    mz_zip_archive zip{};
    assert(mz_zip_writer_init_heap(&zip, 0, 0));
    for (const auto& [name, text] : files) {
        assert(mz_zip_writer_add_mem(&zip, name.c_str(), text.data(), text.size(), MZ_BEST_COMPRESSION));
    }
    void* data = nullptr;
    size_t size = 0;
    assert(mz_zip_writer_finalize_heap_archive(&zip, &data, &size));
    const auto* bytes = static_cast<const uint8_t*>(data);
    std::vector<uint8_t> result(bytes, bytes + size);
    mz_free(data);
    mz_zip_writer_end(&zip);
    return result;
}

void Write(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

size_t CountFiles(const fs::path& dir) {
    size_t count = 0;
    for (const auto& entry : fs::recursive_directory_iterator(dir)) count += entry.is_regular_file() ? 1 : 0;
    return count;
}

fs::path FreshGameDir() {
    const fs::path dir = fs::temp_directory_path() / ("sw_mp_update_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    Write(dir / "sw_mp_starter.exe", "old starter");
    Write(dir / "sw_mp.dll", "old dll");
    Write(dir / "sw_mp.ini", "my settings");
    return dir;
}

void VersionsAreComparedAsNumbers() {
    assert(IsNewer("v0.3.6", "v0.3.5"));
    assert(IsNewer("v0.10.0", "v0.9.9"));
    assert(!IsNewer("v0.3.5", "v0.3.5"));
    assert(!IsNewer("v0.3.4", "v0.3.5"));
    assert(!IsNewer("nightly", "v0.3.5"));
    assert(!IsNewer("v1.0.0", "legacy"));
}

void ReleaseIsReadFromTheFeed() {
    const auto release = ParseRelease(R"({"tag_name": "v0.4.0", "assets": [
        {"browser_download_url": "https://example.com/a.tar.gz"},
        {"browser_download_url": "https:\/\/example.com\/b.zip"}], "body": "say \"hi\""})");
    assert(release && release->tag == "v0.4.0" && release->zipUrl == "https://example.com/b.zip");
    assert(!ParseRelease(R"({"tag_name": "v0.4.0", "assets": []})"));
    assert(!ParseRelease(R"({"message": "API rate limit exceeded"})"));
    assert(!ParseRelease(""));
}

void UpdateReplacesFilesAndKeepsSettings() {
    const fs::path dir = FreshGameDir();
    std::string error;
    assert(InstallPackage(MakeZip({{"sw_mp_starter.exe", "new starter"}, {"sw_mp.dll", "new dll"}, {"sw_mp.ini", "defaults"},
                                   {"mod_data\\GUI\\a.scr", "screen"}}), dir.string(), kRules, error));
    assert(Read(dir / "sw_mp_starter.exe") == "new starter");
    assert(Read(dir / "sw_mp.dll") == "new dll");
    assert(Read(dir / "sw_mp.ini") == "my settings");
    assert(Read(dir / "mod_data" / "GUI" / "a.scr") == "screen");
    assert(CountFiles(dir) == 4);
    fs::remove_all(dir);
}

void BadPackagesChangeNothing() {
    const fs::path dir = FreshGameDir();
    const std::string starter = "sw_mp_starter.exe";
    const Contents good = {{starter, "new"}, {"sw_mp.dll", "new"}};
    std::vector<std::vector<uint8_t>> packages = {{1, 2, 3}, MakeZip({{starter, "new"}})};
    for (const char* name : {"../evil.txt", "mod_data/../../evil.txt", "C:/evil.txt", "StarWolves.exe", "DATA/Data.dat"}) {
        Contents files = good;
        files.push_back({name, "x"});
        packages.push_back(MakeZip(files));
    }
    for (const auto& package : packages) {
        std::string error;
        assert(!InstallPackage(package, dir.string(), kRules, error));
        assert(!error.empty());
        assert(Read(dir / starter) == "old starter" && Read(dir / "sw_mp.dll") == "old dll");
        assert(CountFiles(dir) == 3);
    }
    fs::remove_all(dir);
}

void LockedFileRollsEverythingBack() {
    const fs::path dir = FreshGameDir();
    const HANDLE locked = CreateFileA((dir / "sw_mp.dll").string().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, 0, nullptr);
    assert(locked != INVALID_HANDLE_VALUE);
    std::string error;
    assert(!InstallPackage(MakeZip({{"a_new.txt", "new"}, {"sw_mp_starter.exe", "new"}, {"sw_mp.dll", "new"}}),
                           dir.string(), kRules, error));
    CloseHandle(locked);
    assert(Read(dir / "sw_mp_starter.exe") == "old starter" && Read(dir / "sw_mp.dll") == "old dll");
    assert(CountFiles(dir) == 3);
    fs::remove_all(dir);
}

void OnlyOwnLeftoversAreRemoved() {
    const fs::path dir = FreshGameDir();
    Write(dir / "sw_mp_starter.exe.swmp-old", "x");
    Write(dir / "backup.old", "x");
    RemoveReplacedFiles(dir.string());
    assert(!fs::exists(dir / "sw_mp_starter.exe.swmp-old") && fs::exists(dir / "backup.old"));
    fs::remove_all(dir);
}

}

int main() {
    VersionsAreComparedAsNumbers();
    ReleaseIsReadFromTheFeed();
    UpdateReplacesFilesAndKeepsSettings();
    BadPackagesChangeNothing();
    LockedFileRollsEverythingBack();
    OnlyOwnLeftoversAreRemoved();
    std::printf("[PASS] test_updater: all assertions passed\n");
    return 0;
}
