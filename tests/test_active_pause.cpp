#include "../src/hooks/ActivePauseController.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

static void TestPauseResumeRestoresPriorSpeed() {
    swmp::ActivePauseController ctrl;
    assert(ctrl.GetCurrentMode() == swmp::kPauseMode1x);
    assert(ctrl.GetLastNonZeroSpeedMode() == swmp::kPauseMode1x);
    assert(!ctrl.IsCooldownActive(0));
    assert(ctrl.GetBannerText(0).empty());

    auto d1 = ctrl.RequestLocalTogglePause(100, "Ace", true);
    assert(d1.accepted);
    assert(d1.targetMode == swmp::kPauseModePaused);
    assert(d1.shouldSendPacket);
    assert(!d1.shouldBroadcastAuthoritative);
    assert(d1.seq == 1);
    assert(ctrl.GetCurrentMode() == swmp::kPauseModePaused);
    assert(ctrl.GetLastNonZeroSpeedMode() == swmp::kPauseMode1x);
    assert(ctrl.GetBannerText(100) == "PAUSED by Ace");

    auto d2 = ctrl.RequestLocalTogglePause(600, "Viper", false);
    assert(d2.accepted);
    assert(d2.targetMode == swmp::kPauseMode1x);
    assert(d2.seq == 2);
    assert(ctrl.GetBannerText(600) == "RESUMED (1x) by Viper");

    auto dSpeed2 = ctrl.RequestLocalSetMode(700, swmp::kPauseMode2x, "Ace", true);
    assert(dSpeed2.accepted);
    assert(dSpeed2.targetMode == swmp::kPauseMode2x);
    assert(ctrl.GetLastNonZeroSpeedMode() == swmp::kPauseMode2x);
    assert(ctrl.GetBannerText(700) == "SPEED 2x by Ace");

    auto dPause2 = ctrl.RequestLocalTogglePause(1200, "Ace", true);
    assert(dPause2.accepted);
    assert(dPause2.targetMode == swmp::kPauseModePaused);
    assert(ctrl.GetBannerText(1200) == "PAUSED by Ace");

    auto dResume2 = ctrl.RequestLocalTogglePause(1700, "Viper", false);
    assert(dResume2.accepted);
    assert(dResume2.targetMode == swmp::kPauseMode2x);
    assert(ctrl.GetBannerText(1700) == "RESUMED (2x) by Viper");

    auto dSpeed4 = ctrl.RequestLocalSetMode(1800, swmp::kPauseMode4x, "Viper", false);
    assert(dSpeed4.accepted);
    assert(dSpeed4.targetMode == swmp::kPauseMode4x);
    assert(ctrl.GetBannerText(1800) == "SPEED 4x by Viper");

    auto dPause4Blocked = ctrl.RequestLocalTogglePause(1900, "Ace", true);
    assert(!dPause4Blocked.accepted);
    assert(std::strcmp(dPause4Blocked.rejectReason, "cooldown") == 0);

    auto dPause4 = ctrl.RequestLocalTogglePause(2200, "Ace", true);
    assert(dPause4.accepted);
    assert(dPause4.targetMode == swmp::kPauseModePaused);

    auto dResume4 = ctrl.RequestLocalTogglePause(2700, "Ace", true);
    assert(dResume4.accepted);
    assert(dResume4.targetMode == swmp::kPauseMode4x);
    assert(ctrl.GetBannerText(2700) == "RESUMED (4x) by Ace");
}

static void TestCooldownBoundariesAndDoubleToggle() {
    swmp::ActivePauseController ctrl;

    auto first = ctrl.RequestLocalTogglePause(1000, "Ace", true);
    assert(first.accepted);
    assert(ctrl.IsCooldownActive(1000));
    assert(ctrl.GetCooldownRemainingMs(1000) == 500);
    assert(ctrl.IsCooldownActive(1499));
    assert(ctrl.GetCooldownRemainingMs(1499) == 1);

    auto blockedToggle = ctrl.RequestLocalTogglePause(1250, "Ace", true);
    assert(!blockedToggle.accepted);
    assert(!blockedToggle.shouldSendPacket);
    assert(blockedToggle.targetMode == swmp::kPauseModePaused);
    assert(std::strcmp(blockedToggle.rejectReason, "cooldown") == 0);
    assert(ctrl.GetCurrentMode() == swmp::kPauseModePaused);
    assert(ctrl.GetNextSeq() == 2);

    auto blockedSet = ctrl.RequestLocalSetMode(1499, swmp::kPauseMode2x, "Ace", true);
    assert(!blockedSet.accepted);
    assert(std::strcmp(blockedSet.rejectReason, "cooldown") == 0);

    assert(!ctrl.IsCooldownActive(1500));
    assert(ctrl.GetCooldownRemainingMs(1500) == 0);

    auto allowed = ctrl.RequestLocalTogglePause(1500, "Ace", true);
    assert(allowed.accepted);
    assert(allowed.targetMode == swmp::kPauseMode1x);
    assert(allowed.shouldSendPacket);
    assert(allowed.seq == 2);

    auto speedImmediate = ctrl.RequestLocalSetMode(1550, swmp::kPauseMode2x, "Ace", true);
    assert(speedImmediate.accepted);
    assert(speedImmediate.targetMode == swmp::kPauseMode2x);
    assert(speedImmediate.shouldSendPacket);

    auto speedTo4x = ctrl.RequestLocalSetMode(1600, swmp::kPauseMode4x, "Ace", true);
    assert(speedTo4x.accepted);
    assert(speedTo4x.targetMode == swmp::kPauseMode4x);
}

static void TestRedundantSameMode() {
    swmp::ActivePauseController ctrl;

    auto sameLocal = ctrl.RequestLocalSetMode(100, swmp::kPauseMode1x, "Ace", true);
    assert(!sameLocal.accepted);
    assert(!sameLocal.shouldSendPacket);
    assert(std::strcmp(sameLocal.rejectReason, "same_mode") == 0);

    auto sameRemote = ctrl.ApplyRemoteSetPause(100, swmp::kPauseMode1x, "Viper", false, true);
    assert(!sameRemote.accepted);
    assert(!sameRemote.shouldBroadcastAuthoritative);
    assert(std::strcmp(sameRemote.rejectReason, "same_mode") == 0);
}

static void TestSimultaneousCrossingTieBreaking() {
    swmp::ActivePauseController host;
    swmp::ActivePauseController client;

    host.Reset(swmp::kPauseModePaused);
    client.Reset(swmp::kPauseModePaused);

    auto hostLocal = host.RequestLocalTogglePause(2000, "Ace", true);
    assert(hostLocal.accepted && hostLocal.targetMode == swmp::kPauseMode1x);

    auto clientLocal = client.RequestLocalSetMode(2020, swmp::kPauseMode2x, "Viper", false);
    assert(clientLocal.accepted && clientLocal.targetMode == swmp::kPauseMode2x);

    auto hostHandlesClient = host.ApplyRemoteSetPause(2080, clientLocal.targetMode, "Viper", false, true);
    assert(!hostHandlesClient.accepted);
    assert(hostHandlesClient.shouldBroadcastAuthoritative);
    assert(hostHandlesClient.targetMode == swmp::kPauseMode1x);
    assert(std::strcmp(hostHandlesClient.rejectReason, "host_authority_conflict") == 0);
    assert(host.GetCurrentMode() == swmp::kPauseMode1x);
    assert(host.GetLastActorName() == "Ace");
    assert(host.WasLastChangeByHost());

    auto clientHandlesHost = client.ApplyRemoteSetPause(2080, hostLocal.targetMode, "Ace", true, false);
    assert(clientHandlesHost.accepted);
    assert(!clientHandlesHost.shouldBroadcastAuthoritative);
    assert(clientHandlesHost.targetMode == swmp::kPauseMode1x);
    assert(client.GetCurrentMode() == swmp::kPauseMode1x);
    assert(client.GetLastActorName() == "Ace");
    assert(client.WasLastChangeByHost());
    assert(client.GetBannerText(2080) == "SPEED 1x by Ace");

    assert(host.GetCurrentMode() == client.GetCurrentMode());

    auto clientPause = client.RequestLocalTogglePause(3000, "Viper", false);
    assert(clientPause.accepted && clientPause.targetMode == swmp::kPauseModePaused);
    auto hostAcceptsOutsideCooldown = host.ApplyRemoteSetPause(3050, clientPause.targetMode, "Viper", false, true);
    assert(hostAcceptsOutsideCooldown.accepted);
    assert(!hostAcceptsOutsideCooldown.shouldBroadcastAuthoritative);
    assert(host.GetCurrentMode() == swmp::kPauseModePaused);
    assert(host.GetLastActorName() == "Viper");
    assert(!host.WasLastChangeByHost());
    assert(host.GetBannerText(3050) == "PAUSED by Viper");
}

static void TestClientRejectsNonHostCollisionDuringCooldown() {
    swmp::ActivePauseController client;
    auto local = client.RequestLocalTogglePause(5000, "Viper", false);
    assert(local.accepted && local.targetMode == swmp::kPauseModePaused);

    auto remoteNonHost = client.ApplyRemoteSetPause(5100, swmp::kPauseMode1x, "Wingman", false, false);
    assert(!remoteNonHost.accepted);
    assert(!remoteNonHost.shouldBroadcastAuthoritative);
    assert(std::strcmp(remoteNonHost.rejectReason, "cooldown") == 0);
    assert(client.GetCurrentMode() == swmp::kPauseModePaused);
}

static void TestBannerExpiryAndFormatting() {
    swmp::ActivePauseController ctrl;

    auto d = ctrl.RequestLocalTogglePause(1000, "Ace", true);
    assert(d.accepted);
    assert(ctrl.GetBannerVisibleUntilMs() == 4000);
    assert(ctrl.GetBannerText(1000) == "PAUSED by Ace");
    assert(ctrl.GetBannerText(3999) == "PAUSED by Ace");
    assert(ctrl.GetBannerText(4000).empty());
    assert(ctrl.GetBannerText(9999).empty());
    assert(ctrl.GetBannerText(500).empty());
}

static void TestInvalidModeClampingAndEmptySender() {
    assert(swmp::ClampPauseMode(-99) == swmp::kPauseModePaused);
    assert(swmp::ClampPauseMode(0) == swmp::kPauseModePaused);
    assert(swmp::ClampPauseMode(1) == swmp::kPauseMode1x);
    assert(swmp::ClampPauseMode(2) == swmp::kPauseMode2x);
    assert(swmp::ClampPauseMode(3) == swmp::kPauseMode4x);
    assert(swmp::ClampPauseMode(42) == swmp::kPauseMode4x);

    swmp::ActivePauseController ctrl;

    auto clampedLow = ctrl.RequestLocalSetMode(100, -5, "   ", true);
    assert(clampedLow.accepted);
    assert(clampedLow.targetMode == swmp::kPauseModePaused);
    assert(ctrl.GetLastActorName() == "Host");
    assert(ctrl.GetBannerText(100) == "PAUSED by Host");

    auto clampedHigh = ctrl.ApplyRemoteSetPause(200, 99, "", true, false);
    assert(clampedHigh.accepted);
    assert(clampedHigh.targetMode == swmp::kPauseMode4x);
    assert(ctrl.GetLastActorName() == "Host");
    assert(ctrl.GetBannerText(200) == "RESUMED (4x) by Host");

    auto clientEmpty = ctrl.ApplyRemoteSetPause(1000, swmp::kPauseModePaused, "\t ", false, true);
    assert(clientEmpty.accepted);
    assert(clientEmpty.targetMode == swmp::kPauseModePaused);
    assert(ctrl.GetLastActorName() == "Client");
    assert(ctrl.GetBannerText(1000) == "PAUSED by Client");
}

static void TestResetAndCustomConfig() {
    swmp::ActivePauseConfig cfg{};
    cfg.toggleCooldownMs = 250;
    cfg.bannerDurationMs = 1000;
    swmp::ActivePauseController ctrl(cfg);

    auto d = ctrl.RequestLocalTogglePause(100, "Ace", true);
    assert(d.accepted);
    assert(ctrl.GetCooldownRemainingMs(200) == 150);
    assert(!ctrl.IsCooldownActive(350));
    assert(ctrl.GetBannerText(1099) == "PAUSED by Ace");
    assert(ctrl.GetBannerText(1100).empty());

    ctrl.Reset(swmp::kPauseMode2x);
    assert(ctrl.GetCurrentMode() == swmp::kPauseMode2x);
    assert(ctrl.GetLastNonZeroSpeedMode() == swmp::kPauseMode2x);
    assert(ctrl.GetLastActorName().empty());
    assert(!ctrl.WasLastChangeByHost());
    assert(ctrl.GetLastChangeTimestampMs() == 0);
    assert(ctrl.GetNextSeq() == 1);
    assert(!ctrl.IsCooldownActive(10));
    assert(ctrl.GetBannerText(10).empty());

    ctrl.Reset(swmp::kPauseModePaused);
    assert(ctrl.GetCurrentMode() == swmp::kPauseModePaused);
    assert(ctrl.GetLastNonZeroSpeedMode() == swmp::kPauseMode1x);
}

static void TestEarlyTimestampZeroSafe() {
    swmp::ActivePauseController ctrl;
    assert(!ctrl.IsCooldownActive(0));
    assert(ctrl.GetCooldownRemainingMs(0) == 0);

    auto d = ctrl.RequestLocalTogglePause(0, "Ace", true);
    assert(d.accepted);
    assert(d.targetMode == swmp::kPauseModePaused);
    assert(ctrl.IsCooldownActive(0));
    assert(ctrl.GetCooldownRemainingMs(499) == 1);
    assert(!ctrl.IsCooldownActive(500));
    assert(ctrl.GetBannerText(2999) == "PAUSED by Ace");
    assert(ctrl.GetBannerText(3000).empty());
}

int main() {
    TestPauseResumeRestoresPriorSpeed();
    TestCooldownBoundariesAndDoubleToggle();
    TestRedundantSameMode();
    TestSimultaneousCrossingTieBreaking();
    TestClientRejectsNonHostCollisionDuringCooldown();
    TestBannerExpiryAndFormatting();
    TestInvalidModeClampingAndEmptySender();
    TestResetAndCustomConfig();
    TestEarlyTimestampZeroSafe();

    std::printf("[PASS] test_active_pause: all assertions passed\n");
    return 0;
}
