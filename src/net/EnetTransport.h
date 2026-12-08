#pragma once

#include "INetTransport.h"
#include <unordered_map>

typedef struct _ENetHost ENetHost;
typedef struct _ENetPeer ENetPeer;

namespace swmp {

class EnetTransport final : public INetTransport {
public:
    EnetTransport();
    ~EnetTransport() override;

    bool StartHost(uint16_t port, uint32_t maxClients) override;
    bool Connect(const std::string& host, uint16_t port) override;
    void Disconnect() override;

    void Send(uint32_t peerId, uint8_t channel, const void* data, size_t len, bool reliable) override;
    void Broadcast(uint8_t channel, const void* data, size_t len, bool reliable) override;
    void Poll(std::vector<NetEvent>& outEvents) override;

    bool IsActive() const override { return m_host != nullptr; }
    bool IsHost() const override { return m_isHost; }
    bool IsConnected() const override { return !m_peers.empty(); }
    uint32_t GetPeerCount() const override { return static_cast<uint32_t>(m_peers.size()); }
    uint32_t GetRttMs() const override;

    static constexpr uint8_t kChanUnreliable = 0;
    static constexpr uint8_t kChanReliable   = 1;

private:
    ENetHost* m_host = nullptr;
    bool m_isHost = false;
    uint32_t m_nextPeerId = 1;
    std::unordered_map<uint32_t, ENetPeer*> m_peers;
};

} // namespace swmp
