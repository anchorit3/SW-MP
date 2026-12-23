#pragma once

#include <cstdint>
#include <string>

namespace swmp {

constexpr uint64_t kPauseToggleCooldownMs = 500;
constexpr uint64_t kPauseBannerDurationMs = 3000;

constexpr int32_t kPauseModePaused = 0;
constexpr int32_t kPauseMode1x     = 1;
constexpr int32_t kPauseMode2x     = 2;
constexpr int32_t kPauseMode4x     = 3;

/// Timing parameters for ActivePauseController.
struct ActivePauseConfig {
    uint64_t toggleCooldownMs = kPauseToggleCooldownMs;
    uint64_t bannerDurationMs = kPauseBannerDurationMs;
};

/// Result returned when evaluating a local or remote pause/speed request.
struct PauseDecision {
    bool        accepted = false;
    int32_t     targetMode = kPauseMode1x;
    bool        shouldSendPacket = false;
    bool        shouldBroadcastAuthoritative = false;
    const char* rejectReason = nullptr;
    uint32_t    seq = 0;
};

/// Clamps an arbitrary integer mode into the valid Star Wolves range [0..3].
int32_t ClampPauseMode(int32_t mode);

/// Clock-injected state machine governing coop active pause, cooldown, tie-breaking, and attribution banner.
class ActivePauseController {
public:
    explicit ActivePauseController(ActivePauseConfig config = {});

    void Reset(int32_t initialMode = kPauseMode1x);

    PauseDecision RequestLocalTogglePause(uint64_t nowMs, const std::string& actorName, bool isHost);

    PauseDecision RequestLocalSetMode(uint64_t nowMs, int32_t desiredMode, const std::string& actorName, bool isHost);

    PauseDecision ApplyRemoteSetPause(uint64_t nowMs, int32_t remoteMode, const std::string& remoteSender,
                                      bool remoteIsHost, bool isLocalHost);

    bool IsCooldownActive(uint64_t nowMs) const;
    uint64_t GetCooldownRemainingMs(uint64_t nowMs) const;

    std::string GetBannerText(uint64_t nowMs) const;

    int32_t GetCurrentMode() const { return currentMode_; }
    int32_t GetLastNonZeroSpeedMode() const { return lastNonZeroSpeedMode_; }
    const std::string& GetLastActorName() const { return lastActorName_; }
    bool WasLastChangeByHost() const { return lastActorIsHost_; }
    uint64_t GetLastChangeTimestampMs() const { return lastChangeTimestampMs_; }
    uint32_t GetNextSeq() const { return nextSeq_; }
    uint64_t GetBannerVisibleUntilMs() const { return bannerVisibleUntilMs_; }
    const ActivePauseConfig& GetConfig() const { return config_; }

private:
    static std::string NormalizeActorName(const std::string& name, bool isHost);
    static const char* SpeedLabel(int32_t mode);
    static std::string FormatBanner(int32_t prevMode, int32_t newMode, const std::string& actor);

    void CommitChange(uint64_t nowMs, int32_t newMode, const std::string& actor, bool isHost, bool isPauseToggle);

    ActivePauseConfig config_;
    int32_t           currentMode_ = kPauseMode1x;
    int32_t           lastNonZeroSpeedMode_ = kPauseMode1x;
    std::string       lastActorName_;
    bool              lastActorIsHost_ = false;
    bool              hasLastChange_ = false;
    uint64_t          lastChangeTimestampMs_ = 0;
    bool              hasLastPauseToggle_ = false;
    uint64_t          lastPauseToggleMs_ = 0;
    uint32_t          nextSeq_ = 1;
    bool              hasBanner_ = false;
    uint64_t          bannerVisibleUntilMs_ = 0;
    std::string       bannerText_;
};

} // namespace swmp
