#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace waterengine {

using PeerId = std::uint64_t;
constexpr PeerId kInvalidPeerId = 0;

enum class NetChannel : std::uint8_t {
    ReliableOrdered = 0,   // Lobby, chat, match setup, state sync
    UnreliableSequenced = 1 // High-frequency input / snapshots
};

enum class NetEventType : std::uint8_t {
    Connected = 0,
    Disconnected = 1,
    PacketReceived = 2,
    LobbyCreated = 3,
    LobbyJoined = 4,
    Error = 5
};

struct NetEvent {
    NetEventType type = NetEventType::Error;
    PeerId peer = kInvalidPeerId;
    NetChannel channel = NetChannel::ReliableOrdered;
    std::vector<std::uint8_t> payload;
    std::string message;
};

// Platform-agnostic network transport interface (PC / Mobile / Web).
// Implementations may wrap Steamworks (PC), Epic Online Services (Cross-Platform),
// ENet / UDP (Native), or WebSocket / WebRTC (Web) without changing upper-layer code.
class INetTransport {
public:
    virtual ~INetTransport() = default;

    // Pump platform callbacks and collect pending events into `out_events`.
    virtual void poll(std::vector<NetEvent>& out_events) = 0;

    // Send raw bytes to a target peer on the specified reliability channel.
    virtual bool send(PeerId peer, NetChannel channel, std::span<const std::uint8_t> bytes) = 0;

    // Disconnect a peer or leave the current session.
    virtual void disconnect(PeerId peer, std::string_view reason = {}) = 0;

    // Optional lobby/session entry point (e.g., Steam Lobby / EOS Session / Room URL).
    virtual bool connect(std::string_view address_or_lobby_id) = 0;
};

} // namespace waterengine
