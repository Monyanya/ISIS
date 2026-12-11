#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace comm_poc {

constexpr std::size_t kMaxPacketBytes = 2048;

struct RxDatagram {
    std::array<uint8_t, kMaxPacketBytes> data{};
    std::size_t len = 0;
    bool truncated = false;
};

// The chain runner exchanges CHN1 messages with the Ethernet transport.
class PacketTransport {
public:
    virtual ~PacketTransport() = default;

    // Returns true when readable, false on timeout. Throws on poll errors.
    virtual bool poll(int timeout_ms) = 0;

    // Non-blocking batch receive. Returns 0 if no packet is available.
    virtual int receive(RxDatagram* out, int max_count) = 0;

    // Batch send. chain_poc sends one datagram per stage, but the interface
    // supports multiple entries.
    virtual void send_batch(const uint8_t* const* data,
                            const std::size_t* lengths, int count) = 0;

    virtual int fd() const = 0;
};

}  // namespace comm_poc
