#pragma once

#include "Protocol.h"
#include <windows.h>
#include <cstdint>
#include <cstdio>

namespace swmp {

constexpr uint32_t kMatchHandoffMagic   = 0x53574D50u; // "SWMP"
constexpr uint32_t kMatchResultMagic    = 0x53574D52u; // "SWMR"
constexpr uint32_t kMatchHandoffVersion = 1u;

#pragma pack(push, 1)
struct MatchHandoffFile {
    uint32_t          magic;
    uint32_t          version;
    uint8_t           isHost;
    uint8_t           reserved[3];
    uint16_t          port;
    uint16_t          reserved2;
    ArenaPreset       preset;
    uint8_t           reserved3[3];
    uint32_t          arenaSeq;
    uint32_t          budgetCredits;
    char              playerName[32];
    char              targetIp[64];
    char              resultPath[260];
    PlayerFleetConfig p1Fleet;
    PlayerFleetConfig p2Fleet;
};

struct MatchResultFile {
    uint32_t magic;
    uint32_t version;
    int32_t  creditsEarned;
    uint8_t  outcome;      // 0 = Ended/Closed, 1 = Victory, 2 = Defeat
    uint8_t  wavesCleared;
    uint8_t  reserved[2];
};
#pragma pack(pop)

inline bool WriteMatchHandoff(const char* path, const MatchHandoffFile& data) {
    if (!path || !path[0]) return false;
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const size_t wrote = std::fwrite(&data, 1, sizeof(data), f);
    std::fclose(f);
    return wrote == sizeof(data);
}

inline bool ReadMatchHandoff(const char* path, MatchHandoffFile& out) {
    if (!path || !path[0]) return false;
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    MatchHandoffFile tmp{};
    const size_t n = std::fread(&tmp, 1, sizeof(tmp), f);
    std::fclose(f);
    if (n != sizeof(tmp) || tmp.magic != kMatchHandoffMagic || tmp.version != kMatchHandoffVersion) {
        return false;
    }
    tmp.playerName[sizeof(tmp.playerName) - 1] = '\0';
    tmp.targetIp[sizeof(tmp.targetIp) - 1] = '\0';
    tmp.resultPath[sizeof(tmp.resultPath) - 1] = '\0';
    out = tmp;
    return true;
}

inline bool WriteMatchResult(const char* path, const MatchResultFile& data) {
    if (!path || !path[0]) return false;
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const size_t wrote = std::fwrite(&data, 1, sizeof(data), f);
    std::fclose(f);
    return wrote == sizeof(data);
}

inline bool ReadMatchResult(const char* path, MatchResultFile& out) {
    if (!path || !path[0]) return false;
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    MatchResultFile tmp{};
    const size_t n = std::fread(&tmp, 1, sizeof(tmp), f);
    std::fclose(f);
    if (n != sizeof(tmp) || tmp.magic != kMatchResultMagic || tmp.version != kMatchHandoffVersion) {
        return false;
    }
    out = tmp;
    return true;
}

} // namespace swmp
