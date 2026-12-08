#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace swmp {

struct LanguageInfo {
    std::string  code;
    std::wstring displayName;
    std::string  filePath;
    std::string  gameLocFolder = "Polish";
    bool         useGameLoc    = true;
};

std::wstring Utf8ToWide(const std::string& utf8);
std::string  WideToUtf8(const std::wstring& wide);
std::wstring Cp1250ToWide(const std::string& raw);

class Localization {
public:
    static void Init(const std::string& langDir, const std::string& preferredCode);
    static bool LoadLanguage(const std::string& code);

    static const std::vector<LanguageInfo>& GetLanguages();
    static const LanguageInfo& GetCurrentLanguage();

    static std::wstring Tr(const char* key, const wchar_t* fallback = L"");
    static std::wstring TrFmt(const char* key, const std::vector<std::wstring>& args);
    static const std::unordered_map<std::string, std::wstring>& GetAllStrings();
};

} // namespace swmp
