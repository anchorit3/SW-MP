#include "Localization.h"

#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace swmp {

namespace {

std::vector<LanguageInfo> g_languages;
LanguageInfo g_currentLang{ "pl", L"Polski", "", "Polish", true };
std::unordered_map<std::string, std::wstring> g_strings;

std::string TrimAscii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool ParseIniFile(const std::string& path,
                  std::unordered_map<std::string, std::wstring>& outMap,
                  LanguageInfo& outMeta) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::string raw(static_cast<size_t>(std::max<long>(0, sz)), '\0');
    if (sz > 0) {
        const size_t n = std::fread(raw.data(), 1, static_cast<size_t>(sz), f);
        raw.resize(n);
    }
    std::fclose(f);

    if (raw.size() >= 3 &&
        static_cast<uint8_t>(raw[0]) == 0xEF &&
        static_cast<uint8_t>(raw[1]) == 0xBB &&
        static_cast<uint8_t>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    outMap.clear();
    outMeta.filePath = path;

    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string trimmed = TrimAscii(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = TrimAscii(trimmed.substr(0, eq));
        std::string val = TrimAscii(trimmed.substr(eq + 1));
        if (key.empty()) continue;

        if (key == "lang.code") {
            outMeta.code = ToLowerAscii(val);
        } else if (key == "lang.name") {
            outMeta.displayName = Utf8ToWide(val);
        } else if (key == "lang.game_loc_folder") {
            outMeta.gameLocFolder = val;
        } else if (key == "lang.use_game_loc") {
            outMeta.useGameLoc = (val == "1" || val == "true");
        }
        outMap[key] = Utf8ToWide(val);
    }
    return !outMeta.code.empty();
}

} // namespace

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return std::string();
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Cp1250ToWide(const std::string& raw) {
    if (raw.empty()) return std::wstring();
    const int needed = MultiByteToWideChar(1250, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (needed <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(1250, 0, raw.data(), static_cast<int>(raw.size()), out.data(), needed);
    return out;
}

void Localization::Init(const std::string& langDir, const std::string& preferredCode) {
    g_languages.clear();
    g_strings.clear();

    std::string search = langDir;
    if (!search.empty() && search.back() != '\\' && search.back() != '/') {
        search.push_back('\\');
    }
    const std::string pattern = search + "*.ini";

    WIN32_FIND_DATAA fd{};
    HANDLE hFind = FindFirstFileA(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const std::string fullPath = search + fd.cFileName;
            std::unordered_map<std::string, std::wstring> dummy;
            LanguageInfo info{};
            if (ParseIniFile(fullPath, dummy, info)) {
                g_languages.push_back(std::move(info));
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }

    std::sort(g_languages.begin(), g_languages.end(), [](const LanguageInfo& a, const LanguageInfo& b) {
        return a.code < b.code;
    });

    const std::string want = ToLowerAscii(preferredCode);
    if (!LoadLanguage(want) && !g_languages.empty()) {
        LoadLanguage(g_languages[0].code);
    }
}

bool Localization::LoadLanguage(const std::string& code) {
    const std::string want = ToLowerAscii(code);
    for (const auto& info : g_languages) {
        if (info.code == want) {
            std::unordered_map<std::string, std::wstring> loaded;
            LanguageInfo meta = info;
            if (ParseIniFile(info.filePath, loaded, meta)) {
                g_strings = std::move(loaded);
                g_currentLang = std::move(meta);
                return true;
            }
        }
    }
    return false;
}

const std::vector<LanguageInfo>& Localization::GetLanguages() {
    return g_languages;
}

const LanguageInfo& Localization::GetCurrentLanguage() {
    return g_currentLang;
}

std::wstring Localization::Tr(const char* key, const wchar_t* fallback) {
    if (key) {
        auto it = g_strings.find(key);
        if (it != g_strings.end()) {
            return it->second;
        }
    }
    if (fallback && fallback[0]) return std::wstring(fallback);
    return key ? Utf8ToWide(key) : std::wstring();
}

std::wstring Localization::TrFmt(const char* key, const std::vector<std::wstring>& args) {
    std::wstring text = Tr(key, nullptr);
    for (size_t i = 0; i < args.size(); ++i) {
        wchar_t placeholder[16] = {};
        std::swprintf(placeholder, 16, L"{%zu}", i);
        const std::wstring ph(placeholder);
        size_t pos = 0;
        while ((pos = text.find(ph, pos)) != std::wstring::npos) {
            text.replace(pos, ph.size(), args[i]);
            pos += args[i].size();
        }
    }
    return text;
}

const std::unordered_map<std::string, std::wstring>& Localization::GetAllStrings() {
    return g_strings;
}

} // namespace swmp
