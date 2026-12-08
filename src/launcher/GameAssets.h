#pragma once

#include "../game/HangarCatalog.h"
#include <Windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

struct BlueprintSlot {
    std::string type;     // "BigGun", "SmallGun", "RocketModule", "SystemModule", "TurretModule"
    int         catIndex = 0;
    int         x = 0;    // image_coord X on 512x340 blueprint
    int         y = 0;    // image_coord Y on 512x340 blueprint
    bool        alignRight = false;
};

struct AudioAsset {
    std::vector<uint8_t> bytes;
    std::string          mimeType;
};

class GameAssets {
public:
    static bool Init(const std::string& gameExePath);
    static void LoadGameLocale(const std::string& locFolderName);
    static void Shutdown();

    static bool HasPolishLocOnDisk();
    static bool IsDataLoaded();

    static std::wstring ResolveBaseHullName(bool useGameLoc);
    static std::wstring ResolveHullName(const HullSpec& spec, bool useGameLoc);
    static std::wstring ResolvePilotName(const PilotSpec& spec, bool useGameLoc);
    static std::wstring ResolveModuleName(const ModuleSpec& spec, bool useGameLoc);

    static HBITMAP GetHullBitmap(const char* hullXmlName);
    static HBITMAP GetPilotBitmap(const char* pilotXmlName);
    static HBITMAP GetModuleBitmap(const char* moduleXmlName);
    static HBITMAP GetLogoBitmap();

    static const std::vector<uint8_t>* GetHullPng(const char* hullXmlName);
    static const std::vector<uint8_t>* GetPilotPng(const char* pilotXmlName);
    static const std::vector<uint8_t>* GetModulePng(const char* moduleXmlName);
    static const std::vector<uint8_t>* GetLogoPng();
    static const std::vector<uint8_t>* GetBackgroundPng(int index);
    static const std::vector<uint8_t>* GetUiSpritePng(const char* spriteId);
    static const std::vector<uint8_t>* GetFramePng(const char* frameId);
    static const std::vector<uint8_t>* GetBlueprintPng(const char* hullXmlName);
    static std::vector<BlueprintSlot>  GetHullBlueprintSlots(const char* hullXmlName);
    static const AudioAsset*           GetAudioAsset(const char* audioId);

    static void DrawBitmapAlpha(HDC dst, HBITMAP bmp, int dstX, int dstY, int dstW, int dstH);
    static bool GetBitmapSize(HBITMAP bmp, int& outW, int& outH);
};

} // namespace swmp
