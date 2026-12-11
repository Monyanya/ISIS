#pragma once

#include "config.hpp"
#include "l2.hpp"

namespace comm_poc {

class RawSocket final : public PacketTransport {
public:
    explicit RawSocket(const Config& cfg) : cfg_(cfg) {}
    ~RawSocket() override;
    RawSocket(const RawSocket&) = delete;
    RawSocket& operator=(const RawSocket&) = delete;

    void open();
    bool poll(int timeout_ms) override;
    int receive(RxDatagram* out, int max_count) override;
    void send_batch(const uint8_t* const* data, const std::size_t* lengths, int count) override;
    int fd() const override { return socket_; }

private:
    const Config& cfg_;
    PeerMacs peers_{};
    int socket_ = -1;
    int ifindex_ = 0;
};

} // namespace comm_poc
