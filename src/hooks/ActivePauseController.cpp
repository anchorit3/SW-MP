#include "ActivePauseController.h"

#include <algorithm>
#include <limits>

namespace swmp {

int32_t ClampPauseMode(int32_t mode) {
    return std::clamp(mode, kPauseModePaused, kPauseMode4x);
}

ActivePauseController::ActivePauseController(ActivePauseConfig config)
    : config_(config) {
    Reset(kPauseMode1x);
}

void ActivePauseController::Reset(int32_t initialMode) {
    const int32_t clamped = ClampPauseMode(initialMode);
    currentMode_ = clamped;
    lastNonZeroSpeedMode_ = (clamped > kPauseModePaused) ? clamped : kPauseMode1x;
    lastActorName_.clear();
    lastActorIsHost_ = false;
    hasLastChange_ = false;
    lastChangeTimestampMs_ = 0;
    hasLastPauseToggle_ = false;
    lastPauseToggleMs_ = 0;
    nextSeq_ = 1;
    hasBanner_ = false;
    bannerVisibleUntilMs_ = 0;
    bannerText_.clear();
}

std::string ActivePauseController::NormalizeActorName(const std::string& name, bool isHost) {
    const size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return isHost ? "Host" : "Client";
    }
    const size_t last = name.find_last_not_of(" \t\r\n");
    return name.substr(first, last - first + 1);
}

const char* ActivePauseController::SpeedLabel(int32_t mode) {
    switch (mode) {
    case kPauseMode1x: return "1x";
    case kPauseMode2x: return "2x";
    case kPauseMode4x: return "4x";
    default:           return "PAUSED";
    }
}

std::string ActivePauseController::FormatBanner(int32_t prevMode, int32_t newMode, const std::string& actor) {
    if (newMode == kPauseModePaused) {
        return "PAUSED by " + actor;
    }
    if (prevMode == kPauseModePaused) {
        return std::string("RESUMED (") + SpeedLabel(newMode) + ") by " + actor;
    }
    return std::string("SPEED ") + SpeedLabel(newMode) + " by " + actor;
}

void ActivePauseController::CommitChange(uint64_t nowMs, int32_t newMode, const std::string& actor,
                                         bool isHost, bool isPauseToggle) {
    const int32_t prevMode = currentMode_;
    currentMode_ = newMode;
    if (newMode > kPauseModePaused) {
        lastNonZeroSpeedMode_ = newMode;
    }
    lastActorName_ = actor;
    lastActorIsHost_ = isHost;
    hasLastChange_ = true;
    lastChangeTimestampMs_ = nowMs;
    if (isPauseToggle) {
        hasLastPauseToggle_ = true;
        lastPauseToggleMs_ = nowMs;
    }
    bannerText_ = FormatBanner(prevMode, newMode, actor);
    if (config_.bannerDurationMs > 0) {
        const uint64_t maxVal = std::numeric_limits<uint64_t>::max();
        bannerVisibleUntilMs_ = (nowMs > maxVal - config_.bannerDurationMs)
            ? maxVal
            : nowMs + config_.bannerDurationMs;
        hasBanner_ = true;
    } else {
        bannerVisibleUntilMs_ = nowMs;
        hasBanner_ = false;
    }
}

PauseDecision ActivePauseController::RequestLocalTogglePause(uint64_t nowMs, const std::string& actorName, bool isHost) {
    const int32_t targetMode = (currentMode_ == kPauseModePaused)
        ? lastNonZeroSpeedMode_
        : kPauseModePaused;
    return RequestLocalSetMode(nowMs, targetMode, actorName, isHost);
}

PauseDecision ActivePauseController::RequestLocalSetMode(uint64_t nowMs, int32_t desiredMode,
                                                         const std::string& actorName, bool isHost) {
    PauseDecision decision{};
    const int32_t targetMode = ClampPauseMode(desiredMode);
    if (targetMode == currentMode_) {
        decision.targetMode = currentMode_;
        decision.rejectReason = "same_mode";
        return decision;
    }

    const bool isPauseToggle = (currentMode_ == kPauseModePaused) || (targetMode == kPauseModePaused);
    if (isPauseToggle && IsCooldownActive(nowMs)) {
        decision.targetMode = currentMode_;
        decision.rejectReason = "cooldown";
        return decision;
    }

    const std::string actor = NormalizeActorName(actorName, isHost);
    CommitChange(nowMs, targetMode, actor, isHost, isPauseToggle);

    decision.accepted = true;
    decision.targetMode = targetMode;
    decision.shouldSendPacket = true;
    decision.seq = nextSeq_++;
    return decision;
}

PauseDecision ActivePauseController::ApplyRemoteSetPause(uint64_t nowMs, int32_t remoteMode,
                                                         const std::string& remoteSender,
                                                         bool remoteIsHost, bool isLocalHost) {
    PauseDecision decision{};
    const int32_t targetMode = ClampPauseMode(remoteMode);
    const std::string actor = NormalizeActorName(remoteSender, remoteIsHost);

    if (targetMode == currentMode_) {
        decision.targetMode = currentMode_;
        decision.rejectReason = "same_mode";
        return decision;
    }

    const bool isPauseToggle = (currentMode_ == kPauseModePaused) || (targetMode == kPauseModePaused);
    const bool inCooldown = IsCooldownActive(nowMs);

    if (remoteIsHost && !isLocalHost) {
        CommitChange(nowMs, targetMode, actor, true, isPauseToggle);
        decision.accepted = true;
        decision.targetMode = targetMode;
        decision.seq = nextSeq_++;
        return decision;
    }

    if (isLocalHost && !remoteIsHost && inCooldown) {
        decision.targetMode = currentMode_;
        decision.shouldBroadcastAuthoritative = true;
        decision.rejectReason = "host_authority_conflict";
        return decision;
    }

    if (!isLocalHost && !remoteIsHost && isPauseToggle && inCooldown) {
        decision.targetMode = currentMode_;
        decision.rejectReason = "cooldown";
        return decision;
    }

    CommitChange(nowMs, targetMode, actor, remoteIsHost, isPauseToggle);
    decision.accepted = true;
    decision.targetMode = targetMode;
    decision.seq = nextSeq_++;
    return decision;
}

bool ActivePauseController::IsCooldownActive(uint64_t nowMs) const {
    return GetCooldownRemainingMs(nowMs) > 0;
}

uint64_t ActivePauseController::GetCooldownRemainingMs(uint64_t nowMs) const {
    if (!hasLastPauseToggle_ || config_.toggleCooldownMs == 0) {
        return 0;
    }
    if (nowMs < lastPauseToggleMs_) {
        return 0;
    }
    const uint64_t elapsed = nowMs - lastPauseToggleMs_;
    if (elapsed >= config_.toggleCooldownMs) {
        return 0;
    }
    return config_.toggleCooldownMs - elapsed;
}

std::string ActivePauseController::GetBannerText(uint64_t nowMs) const {
    if (!hasBanner_) {
        return {};
    }
    if (hasLastChange_ && nowMs < lastChangeTimestampMs_) {
        return {};
    }
    if (nowMs >= bannerVisibleUntilMs_) {
        return {};
    }
    return bannerText_;
}

} // namespace swmp
