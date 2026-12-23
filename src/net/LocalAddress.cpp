#include "LocalAddress.h"

#include <WinSock2.h>
#include <WS2tcpip.h>

#include <algorithm>
#include <cstdio>

namespace swmp {

namespace {

constexpr const char* kRouteProbeAddress = "1.1.1.1";
constexpr uint16_t    kRouteProbePort = 53;

std::string ToText(const in_addr& address) {
    char text[INET_ADDRSTRLEN] = {};
    return inet_ntop(AF_INET, &address, text, sizeof(text)) ? text : "";
}

std::string AddressOfDefaultRoute() {
    const SOCKET probe = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (probe == INVALID_SOCKET) return {};
    sockaddr_in remote{};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(kRouteProbePort);
    inet_pton(AF_INET, kRouteProbeAddress, &remote.sin_addr);
    sockaddr_in local{};
    int size = sizeof(local);
    const bool routed = connect(probe, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) == 0 &&
                        getsockname(probe, reinterpret_cast<sockaddr*>(&local), &size) == 0;
    closesocket(probe);
    return routed ? ToText(local.sin_addr) : "";
}

std::vector<std::string> AllAddresses() {
    char host[256] = {};
    if (gethostname(host, sizeof(host)) != 0) return {};
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* found = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &found) != 0) return {};
    std::vector<std::string> addresses;
    for (const addrinfo* entry = found; entry; entry = entry->ai_next) {
        addresses.push_back(ToText(reinterpret_cast<const sockaddr_in*>(entry->ai_addr)->sin_addr));
    }
    freeaddrinfo(found);
    return addresses;
}

bool IsUsable(const std::string& address) {
    return !address.empty() && address != "0.0.0.0" && address.rfind("127.", 0) != 0;
}

}

bool IsVpnAddress(const std::string& address) {
    unsigned first = 0;
    unsigned second = 0;
    if (std::sscanf(address.c_str(), "%u.%u.", &first, &second) != 2) return false;
    const bool isTailscale = first == 100 && second >= 64 && second <= 127;
    const bool isHamachi = first == 25;
    const bool isRadmin = first == 26;
    return isTailscale || isHamachi || isRadmin;
}

std::vector<std::string> PickShareableAddresses(const std::string& routed, const std::vector<std::string>& all) {
    std::vector<std::string> picked;
    const auto add = [&picked](const std::string& address) {
        if (IsUsable(address) && std::find(picked.begin(), picked.end(), address) == picked.end()) picked.push_back(address);
    };
    add(routed);
    for (const std::string& address : all) {
        if (IsVpnAddress(address)) add(address);
    }
    if (picked.empty()) {
        for (const std::string& address : all) add(address);
    }
    return picked;
}

std::vector<std::string> ShareableAddresses() {
    return PickShareableAddresses(AddressOfDefaultRoute(), AllAddresses());
}

}
