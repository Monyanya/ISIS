#pragma once
#include "chain_message.hpp"
#include "packet_transport.hpp"
#include <array>
#include <string>

namespace comm_poc {
constexpr uint16_t kChnEtherType = 0x88B5;
using Mac = std::array<uint8_t, 6>;
using PeerMacs = std::array<Mac, 4>; // 1-based role
Mac parse_mac(const std::string& value);
PeerMacs read_peers(const std::string& dir);
bool delivers(ChainType type, int source, int dest);
std::size_t write_frame(uint8_t* out, std::size_t capacity, const Mac& src, const Mac& dst,
                        const uint8_t* payload, std::size_t length);
bool read_frame(const uint8_t* frame, std::size_t length, const PeerMacs& peers, int role, RxDatagram& out);
}
