#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

struct NetEvent {
    enum class Type : uint8_t {
        Connected = 0,
        Disconnected,
        Packet
    };

    Type type = Type::Packet;
    uint32_t peerId = 0;
    uint8_t channel = 0;
    std::vector<uint8_t> payload;
};

class INetTransport {
public:
    virtual ~INetTransport() = default;

    virtual bool StartHost(uint16_t port, uint32_t maxClients) = 0;
    virtual bool Connect(const std::string& host, uint16_t port) = 0;
    virtual void Disconnect() = 0;

    virtual void Send(uint32_t peerId, uint8_t channel, const void* data, size_t len, bool reliable) = 0;
    virtual void Broadcast(uint8_t channel, const void* data, size_t len, bool reliable) = 0;
    virtual void Poll(std::vector<NetEvent>& outEvents) = 0;

    virtual bool IsActive() const = 0;
    virtual bool IsHost() const = 0;
    virtual bool IsConnected() const = 0;
    virtual uint32_t GetPeerCount() const = 0;
    virtual uint32_t GetRttMs() const = 0;
};

} // namespace swmp
