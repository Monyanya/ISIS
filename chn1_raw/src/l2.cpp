#include "l2.hpp"
#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace comm_poc {
Mac parse_mac(const std::string& s) {
    Mac mac{};
    if (s.size() != 17) throw std::invalid_argument("expected six octets in MAC: " + s);
    for (unsigned i = 0; i < mac.size(); ++i) {
        const char* p = s.data() + 3*i;
        const auto r = std::from_chars(p, p+2, mac[i], 16);
        if (r.ec != std::errc{} || r.ptr != p+2 || (i < 5 && p[2] != ':'))
            throw std::invalid_argument("invalid MAC: " + s);
    }
    if ((mac[0] & 1) || mac == Mac{}) throw std::invalid_argument("expected unicast MAC: " + s);
    return mac;
}

PeerMacs read_peers(const std::string& dir) {
    PeerMacs peers{};
    for (int r = 1; r <= 3; ++r) {
        const auto path = dir + "/pc" + std::to_string(r) + ".mac";
        std::ifstream input(path);
        std::string addr, extra;
        if (!(input >> addr) || (input >> extra)) throw std::runtime_error("expected one MAC in " + path);
        peers[r] = parse_mac(addr);
        for (int i = 1; i < r; ++i)
            if (peers[i] == peers[r]) throw std::runtime_error("duplicate MAC in " + path);
    }
    return peers;
}

bool delivers(ChainType type, int source, int dest) {
    switch (type) {
        case ChainType::Ready: return (source == 2 || source == 3) && dest == 1;
        case ChainType::Data:
        case ChainType::Abort: return source == 1 && (dest == 2 || dest == 3);
        case ChainType::Result: return source == 2 && (dest == 1 || dest == 3);
        case ChainType::Final: return source == 3 && dest == 1;
    }
    return false;
}

std::size_t write_frame(uint8_t* out, std::size_t capacity, const Mac& src, const Mac& dst,
                        const uint8_t* payload, std::size_t length) {
    if (length < kChainHeaderSize || length > kChainMaxDatagram)
        throw std::invalid_argument("invalid CHN1 length");
    const auto size = std::max<std::size_t>(60, 14 + length); // Ethernet minimum without FCS
    if (size > capacity) throw std::length_error("short Ethernet buffer");
    std::copy(dst.begin(), dst.end(), out);
    std::copy(src.begin(), src.end(), out + 6);
    out[12] = kChnEtherType >> 8;
    out[13] = kChnEtherType & 0xff;
    std::memcpy(out + 14, payload, length);
    std::fill(out + 14 + length, out + size, 0);
    return size;
}

bool read_frame(const uint8_t* frame, std::size_t length, const PeerMacs& peers, int role, RxDatagram& out) {
    if (length < 14 + kChainHeaderSize || frame[12] != kChnEtherType >> 8 ||
        frame[13] != (kChnEtherType & 0xff) || std::memcmp(frame, peers[role].data(), 6)) return false;
    ChainHeader h{};
    std::memcpy(&h, frame + 14, sizeof(h));
    if (h.magic != kChainMagic || h.version != kChainVersion ||
        !delivers(static_cast<ChainType>(h.type), h.source, role) ||
        std::memcmp(frame + 6, peers[h.source].data(), 6)) return false;
    const auto bytes = kChainHeaderSize + h.payload_len;
    if (h.payload_len > kChainMaxPayload || bytes > length - 14) return false;
    out.len = bytes;
    out.truncated = false;
    std::memcpy(out.data.data(), frame + 14, bytes);
    return true;
}
}
