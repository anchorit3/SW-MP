#include "EnetTransport.h"
#include "../core/Logger.h"

#include <enet/enet.h>
#include <atomic>
#include <cstring>

namespace swmp {

namespace {

std::atomic<int> g_enetInitRefCount{0};

bool EnsureEnetInit() {
    if (g_enetInitRefCount.fetch_add(1, std::memory_order_acq_rel) == 0) {
        if (enet_initialize() != 0) {
            g_enetInitRefCount.fetch_sub(1, std::memory_order_acq_rel);
            MP_LOG_ERROR("enet_initialize failed");
            return false;
        }
    }
    return true;
}

void ReleaseEnetInit() {
    if (g_enetInitRefCount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        enet_deinitialize();
    }
}

uint32_t GetPeerId(ENetPeer* peer) {
    if (!peer || !peer->data) return 0;
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(peer->data));
}

} // namespace

EnetTransport::EnetTransport() {
    EnsureEnetInit();
}

EnetTransport::~EnetTransport() {
    Disconnect();
    ReleaseEnetInit();
}

bool EnetTransport::StartHost(uint16_t port, uint32_t maxClients) {
    Disconnect();

    ENetAddress addr{};
    addr.host = ENET_HOST_ANY;
    addr.port = port;

    m_host = enet_host_create(&addr, maxClients, 2, 0, 0);
    if (!m_host) {
        MP_LOG_ERROR("EnetTransport::StartHost failed on UDP port %u", port);
        return false;
    }

    m_isHost = true;
    m_nextPeerId = 1;
    MP_LOG_INFO("ENet Host listening on UDP port %u (maxClients=%u)", port, maxClients);
    return true;
}

bool EnetTransport::Connect(const std::string& host, uint16_t port) {
    Disconnect();

    m_host = enet_host_create(nullptr, 1, 2, 0, 0);
    if (!m_host) {
        MP_LOG_ERROR("EnetTransport::Connect failed creating client ENetHost");
        return false;
    }

    ENetAddress addr{};
    if (enet_address_set_host(&addr, host.c_str()) != 0) {
        MP_LOG_ERROR("EnetTransport::Connect invalid host '%s'", host.c_str());
        enet_host_destroy(m_host);
        m_host = nullptr;
        return false;
    }
    addr.port = port;

    ENetPeer* serverPeer = enet_host_connect(m_host, &addr, 2, 0);
    if (!serverPeer) {
        MP_LOG_ERROR("EnetTransport::Connect failed starting handshake to %s:%u", host.c_str(), port);
        enet_host_destroy(m_host);
        m_host = nullptr;
        return false;
    }

    m_isHost = false;
    m_nextPeerId = 1;
    MP_LOG_INFO("ENet Client connecting to %s:%u ...", host.c_str(), port);
    return true;
}

void EnetTransport::Disconnect() {
    if (m_host) {
        for (auto& [id, peer] : m_peers) {
            if (peer) {
                enet_peer_disconnect_now(peer, 0);
                peer->data = nullptr;
            }
        }
        m_peers.clear();
        enet_host_flush(m_host);
        enet_host_destroy(m_host);
        m_host = nullptr;
    }
    m_isHost = false;
    m_nextPeerId = 1;
}

void EnetTransport::Send(uint32_t peerId, uint8_t channel, const void* data, size_t len, bool reliable) {
    if (!m_host || !data || len == 0) return;
    auto it = m_peers.find(peerId);
    if (it == m_peers.end() || !it->second) return;

    const enet_uint32 flags = reliable ? ENET_PACKET_FLAG_RELIABLE : 0u;
    ENetPacket* pkt = enet_packet_create(data, len, flags);
    if (pkt) {
        enet_peer_send(it->second, channel, pkt);
        enet_host_flush(m_host);
    }
}

void EnetTransport::Broadcast(uint8_t channel, const void* data, size_t len, bool reliable) {
    if (!m_host || !data || len == 0 || m_peers.empty()) return;

    const enet_uint32 flags = reliable ? ENET_PACKET_FLAG_RELIABLE : 0u;
    ENetPacket* pkt = enet_packet_create(data, len, flags);
    if (pkt) {
        enet_host_broadcast(m_host, channel, pkt);
        enet_host_flush(m_host);
    }
}

void EnetTransport::Poll(std::vector<NetEvent>& outEvents) {
    outEvents.clear();
    if (!m_host) return;

    ENetEvent ev{};
    while (enet_host_service(m_host, &ev, 0) > 0) {
        if (ev.type == ENET_EVENT_TYPE_CONNECT) {
            const uint32_t id = m_nextPeerId++;
            ev.peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
            enet_peer_timeout(ev.peer, 32, 5000, 15000);
            m_peers[id] = ev.peer;
            outEvents.push_back({ NetEvent::Type::Connected, id, 0, {} });
        } else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) {
            const uint32_t id = GetPeerId(ev.peer);
            m_peers.erase(id);
            ev.peer->data = nullptr;
            outEvents.push_back({ NetEvent::Type::Disconnected, id, 0, {} });
        } else if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
            const uint32_t id = GetPeerId(ev.peer);
            NetEvent netEv;
            netEv.type = NetEvent::Type::Packet;
            netEv.peerId = id;
            netEv.channel = ev.channelID;
            if (ev.packet && ev.packet->data && ev.packet->dataLength > 0) {
                netEv.payload.resize(ev.packet->dataLength);
                std::memcpy(netEv.payload.data(), ev.packet->data, ev.packet->dataLength);
            }
            outEvents.push_back(std::move(netEv));
            if (ev.packet) {
                enet_packet_destroy(ev.packet);
            }
        }
    }
}

uint32_t EnetTransport::GetRttMs() const {
    if (m_peers.empty()) return 0;
    const ENetPeer* p = m_peers.begin()->second;
    return p ? p->roundTripTime : 0;
}

} // namespace swmp
