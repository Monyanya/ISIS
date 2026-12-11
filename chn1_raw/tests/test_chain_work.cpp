#include "chain_message.hpp"
#include "chain_work.hpp"
#include "message.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << '\n';
        ++g_failures;
    }
}

}  // namespace

int main() {
    using namespace comm_poc;

    // Independent IEEE CRC-32 check, including every possible segment boundary.
    constexpr uint8_t digits[] = {'1','2','3','4','5','6','7','8','9'};
    for (std::size_t split = 0; split <= sizeof(digits); ++split) {
        const uint32_t first = crc32(digits, split);
        check(crc32_extend(first, digits + split, sizeof(digits) - split) == 0xcbf43926u,
              "segmented CRC matches the IEEE check value");
    }

    constexpr std::size_t kTestPayload = 1024;
    std::array<uint8_t, kTestPayload> a{};
    std::array<uint8_t, kTestPayload> b{};
    std::array<uint8_t, kTestPayload> c{};
    fill_chain_data(1, a.size(), a.data());
    fill_chain_data(1, b.size(), b.data());
    fill_chain_data(2, c.size(), c.data());
    check(a == b, "deterministic data for same cycle");
    check(!(a == c), "different data for different cycle");

    const uint64_t p1 = chain_process(a.data(), a.size(), 1, 8);
    const uint64_t p2 = chain_process(a.data(), a.size(), 1, 8);
    const uint64_t p3 = chain_process(a.data(), a.size(), 2, 8);
    check(p1 == p2, "deterministic chain_process");
    check(p1 != p3, "role seed changes chain_process");

    std::array<uint64_t, 3> partials{
        chain_process(a.data(), a.size(), 2, 8),
        chain_process(a.data(), a.size(), 3, 8),
        chain_process(a.data(), a.size(), 4, 8),
    };
    const uint64_t folded = chain_fold_partials(partials.data(), partials.size());
    const uint64_t final1 = chain_final(a.data(), a.size(), partials.data(),
                                        partials.size(), 8);
    const uint64_t final2 = chain_final(a.data(), a.size(), partials.data(),
                                        partials.size(), 8);
    check(folded != 0, "fold is non-zero");
    check(final1 == final2, "deterministic chain_final for 4 nodes");
    check(final1 != folded, "final differs from input fold");
    check(final1 != partials[0], "final differs from partial");

    std::array<uint8_t, kChainHeaderSize + kTestPayload> buffer{};
    encode_chain(buffer.data(), buffer.size(), ChainType::Data, 1, 7, 123456,
                 0, 0, a.data(), static_cast<uint16_t>(a.size()));
    DecodedChain decoded{};
    check(decode_chain(buffer.data(), buffer.size(), decoded) == ChainDecodeStatus::Ok,
          "DATA decodes");
    check(decoded.type == ChainType::Data, "DATA type");
    check(decoded.source == 1, "DATA source");
    check(decoded.cycle_id == 7, "DATA cycle");
    check(decoded.timestamp_tx_ns == 123456, "DATA timestamp");
    check(decoded.payload_len == kTestPayload, "DATA payload length");
    check(std::memcmp(decoded.payload, a.data(), a.size()) == 0, "DATA payload");

    buffer[10] ^= 0xff;  // corrupt header/payload and break CRC
    check(decode_chain(buffer.data(), buffer.size(), decoded) == ChainDecodeStatus::BadCrc,
          "CRC rejects corruption");

    if (g_failures != 0) {
        std::cerr << "chain_work_tests: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "chain_work_tests: OK\n";
    return 0;
}
