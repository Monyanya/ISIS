#pragma once

#include "chain_message.hpp"
#include "config.hpp"
#include "packet_transport.hpp"
#include "timing_stats.hpp"

#include <array>
#include <cstdint>

namespace comm_poc {

// Coordinator (role 1) + responders (roles 2..N).
//
//   DATA      1 -> multicast -> all responders
//   RESULT_k  k -> multicast -> all nodes (partial result of responder k)
//   FINAL     N -> multicast -> all nodes (responder N combines all partials)
//
// The coordinator's t1 is when FINAL from role N is received.
class ChainRunner {
public:
    ChainRunner(const Config& cfg, PacketTransport& socket);

    int run();

private:
    uint64_t wait_for_start();
    int run_coordinator(uint64_t start_ns, uint64_t end_ns);
    int run_responder(uint64_t start_ns, uint64_t end_ns);

    // The returned slot remains valid until the next receive_one call.
    const RxDatagram* receive_one(int timeout_ms, uint64_t* receive_ns = nullptr);
    bool decode_one(const RxDatagram& datagram, DecodedChain& out);
    void send_message(ChainType type, uint32_t cycle_id, uint64_t timestamp_ns,
                      uint64_t result_hash, uint64_t input_hash, const uint8_t* payload,
                      uint16_t payload_len);
    void send_ready();
    void maybe_progress(uint64_t cycles, uint64_t completed, uint64_t timeouts,
                        uint64_t invalid);

    Config cfg_;
    PacketTransport& socket_;
    std::array<uint8_t, kChainMaxDatagram> tx_{};
    static constexpr int kRxBatch = 32;
    std::array<RxDatagram, kRxBatch> rx_batch_{};
    int rx_count_ = 0;
    int rx_index_ = 0;
    TimingStats stats_;
    uint64_t malformed_ = 0;
    uint64_t send_errors_ = 0;
    uint64_t receive_errors_ = 0;
};

}  // namespace comm_poc
