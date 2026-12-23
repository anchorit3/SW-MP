#pragma once

#include <algorithm>
#include <cstddef>
#include <string>

namespace swmp {

enum class LobbyBannerKind {
    HintEdit,
    NextFleetMeanwhile,
    StatusFailed,
    PartnerDisconnected,
    PartnerLeft,
};

inline std::string SanitizeChatText(const std::string& raw, size_t maxLen = 191) {
    std::string out;
    out.reserve((std::min)(raw.size(), maxLen));
    for (unsigned char c : raw) {
        if (c < 0x20u) {
            if (c == '\t' || c == '\r' || c == '\n') {
                if (!out.empty() && out.back() != ' ') out.push_back(' ');
            }
            continue;
        }
        out.push_back(c == '|' ? '/' : static_cast<char>(c));
        if (out.size() >= maxLen) break;
    }
    const size_t first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    const size_t last = out.find_last_not_of(' ');
    return out.substr(first, last - first + 1);
}

inline std::string FormatScreenChatLine(const std::string& sender, const std::string& text) {
    const std::string cleanText = SanitizeChatText(text, 191);
    if (cleanText.empty()) return {};
    std::string cleanSender = SanitizeChatText(sender, 31);
    if (cleanSender.empty()) cleanSender = "Player";
    return "[CHAT] " + cleanSender + ": " + cleanText;
}

inline LobbyBannerKind ResolveLobbyBannerKind(bool isConnected,
                                              bool isActive,
                                              bool partnerDisconnected,
                                              bool connectionLost,
                                              bool partnerLeftMatch) {
    if (!isConnected) {
        if (partnerDisconnected) return LobbyBannerKind::PartnerDisconnected;
        if (connectionLost) return LobbyBannerKind::StatusFailed;
        if (partnerLeftMatch) return LobbyBannerKind::PartnerLeft;
        return isActive ? LobbyBannerKind::NextFleetMeanwhile : LobbyBannerKind::HintEdit;
    }
    return partnerLeftMatch ? LobbyBannerKind::PartnerLeft : LobbyBannerKind::HintEdit;
}

}
