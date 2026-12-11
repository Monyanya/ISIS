#include "l2.hpp"
#include <iostream>
#include <vector>
#include <cstring>

int main() {
    using namespace comm_poc;
    PeerMacs p{};
    for (int i = 1; i <= 3; ++i) p[i] = {2,0,0,0,0,static_cast<uint8_t>(i)};
    for (int t = 0; t <= 4; ++t) {
        const auto type = static_cast<ChainType>(t);
        for (int s = 1; s <= 3; ++s) {
            for (int d = 1; d <= 3; ++d) {
                for (int len : {0, 1, 1024, 1400}) {
                    std::vector<uint8_t> data(len, 0xab);
                    uint8_t packet[kChainMaxDatagram], frame[1514];
                    encode_chain(packet, sizeof(packet), type, s, 9, 0, 0, 0, data.data(), len);
                    auto n = write_frame(frame, sizeof(frame), p[s], p[d], packet, kChainHeaderSize+len);
                    if (n != std::max<size_t>(60,14+kChainHeaderSize+len)) return 1;
                    const bool routes[5][3][3] = {
                        {{0,0,0},{1,0,0},{1,0,0}}, {{0,1,1},{0,0,0},{0,0,0}},
                        {{0,0,0},{1,0,1},{0,0,0}}, {{0,0,0},{0,0,0},{1,0,0}},
                        {{0,1,1},{0,0,0},{0,0,0}}};
                    RxDatagram rx{};
                    if (read_frame(frame, n, p, d, rx) != routes[t][s-1][d-1]) return 2;
                    if (routes[t][s-1][d-1]) {
                        DecodedChain msg{};
                        if (rx.len != kChainHeaderSize+len || decode_chain(rx.data.data(), rx.len, msg) != ChainDecodeStatus::Ok) return 3;
                        if (len && std::memcmp(msg.payload, data.data(), len)) return 4;
                        if (read_frame(frame, 14+kChainHeaderSize+len-1, p, d, rx)) return 5;
                        frame[6] ^= 0x20;
                        if (read_frame(frame,n,p,d,rx)) return 6;
                        frame[6] ^= 0x20;
                        frame[12] = 8; frame[13] = 0;
                        if (read_frame(frame,n,p,d,rx)) return 7;
                    }
                }
            }
        }
    }
    std::cout << "CHN1 Ethernet framing and routing OK\n";
}
