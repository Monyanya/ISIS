#include "chain_work.hpp"

namespace comm_poc {

namespace {

uint64_t splitmix64(uint64_t& state) {
    state += 0x9E3779B97F4A7C15ULL;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

uint64_t mix_bytes(uint64_t hash, const uint8_t* data, std::size_t len, int iterations) {
    for (int n = 0; n < iterations; ++n) {
        for (std::size_t i = 0; i < len; ++i) {
            hash ^= static_cast<uint64_t>(data[i]) + 0x9E3779B97F4A7C15ULL;
            hash *= 0x100000001B3ULL;
            hash ^= hash >> 32;
        }
        hash ^= static_cast<uint64_t>(n) * 0xD6E8FEB86659FD93ULL;
        hash ^= hash >> 29;
    }
    return hash;
}

}  // namespace

void fill_chain_data(uint32_t cycle_id, std::size_t len, uint8_t* out) {
    if (out == nullptr || len == 0) {
        return;
    }
    uint64_t state = 0xC0FFEE1234567890ULL ^ (static_cast<uint64_t>(cycle_id) << 1);
    for (std::size_t i = 0; i < len; ++i) {
        const uint64_t v = splitmix64(state);
        out[i] = static_cast<uint8_t>(v >> ((i % 8) * 8));
    }
}

uint64_t chain_process(const uint8_t* data, std::size_t len, uint64_t seed,
                       int iterations) {
    uint64_t hash = 1469598103934665603ULL ^ (seed * 0x9E3779B97F4A7C15ULL);
    hash ^= static_cast<uint64_t>(len);
    return mix_bytes(hash, data, len, iterations);
}

uint64_t chain_fold_partials(const uint64_t* partials, std::size_t count) {
    uint64_t hash = 1469598103934665603ULL ^ (static_cast<uint64_t>(count) *
                                              0x9E3779B97F4A7C15ULL);
    for (std::size_t i = 0; i < count; ++i) {
        hash ^= partials[i] + (static_cast<uint64_t>(i) * 0xD6E8FEB86659FD93ULL);
        hash *= 0x100000001B3ULL;
        hash ^= hash >> 32;
    }
    return hash;
}

uint64_t chain_final(const uint8_t* data, std::size_t len, const uint64_t* partials,
                     std::size_t count, int iterations) {
    uint64_t hash = chain_process(data, len, 0xA5A5A5A5ULL, iterations);
    for (std::size_t i = 0; i < count; ++i) {
        hash ^= partials[i] + 0x9E3779B97F4A7C15ULL;
        hash *= 0x100000001B3ULL;
        hash ^= hash >> 31;
    }
    hash = mix_bytes(hash, data, len, iterations);
    return hash;
}

uint64_t chain_combine(const uint8_t* data, std::size_t len, uint64_t result2,
                       int iterations) {
    const uint64_t partials[2] = {result2, 0};
    return chain_final(data, len, partials, 1, iterations);
}

}  // namespace comm_poc
