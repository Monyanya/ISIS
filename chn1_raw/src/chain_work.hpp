#pragma once

#include <cstddef>
#include <cstdint>

namespace comm_poc {

constexpr std::size_t kChainDataMax = 1400;

// Deterministic per-cycle input data. This is the data computer 1 sends.
// The caller owns the buffer; no allocation is done in the measurement loop.
void fill_chain_data(uint32_t cycle_id, std::size_t len, uint8_t* out);

// Real, measurable CPU work: FNV-1a-style mixing repeated `iterations` times.
// It is deliberately not a sleep or an empty stub; the result is checked by the
// next stage and by computer 1.
uint64_t chain_process(const uint8_t* data, std::size_t len, uint64_t seed,
                       int iterations);

// Deterministically fold one partial result per responder (roles 2..N).
uint64_t chain_fold_partials(const uint64_t* partials, std::size_t count);

// Final result over DATA and all responder partials (roles 2..N).
uint64_t chain_final(const uint8_t* data, std::size_t len, const uint64_t* partials,
                     std::size_t count, int iterations);

// Kept for the 3-node regression test.
uint64_t chain_combine(const uint8_t* data, std::size_t len, uint64_t result2,
                       int iterations);

}  // namespace comm_poc

