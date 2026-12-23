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

inline std::string TruncateUtf8(const std::string& text, size_t maxBytes) {
    if (text.size() <= maxBytes) return text;
    size_t len = maxBytes;
    while (len > 0 && (static_cast<unsigned char>(text[len]) & 0xC0u) == 0x80u) {
        --len;
    }
    return text.substr(0, len);
}

inline std::string SanitizeChatText(const std::string& raw, size_t maxLen = 191) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c < 0x20u) {
            if (c == '\t' || c == '\r' || c == '\n') {
                if (!out.empty() && out.back() != ' ') out.push_back(' ');
            }
            continue;
        }
        out.push_back(c == '|' ? '/' : static_cast<char>(c));
    }
    const size_t first = out.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    size_t last = out.find_last_not_of(' ');
    out = out.substr(first, last - first + 1);
    out = TruncateUtf8(out, maxLen);
    last = out.find_last_not_of(' ');
    return last == std::string::npos ? std::string{} : out.substr(0, last + 1);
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
