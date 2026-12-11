#pragma once

#include <cstdint>
#include <vector>

namespace comm_poc {

inline constexpr uint64_t kBudget200msNs = 200000000ULL;

struct TimingStats {
    std::vector<uint64_t> samples;
    uint64_t over_200ms_count = 0;
    long double sum_ns = 0.0L;
    long double sum_sq_ns = 0.0L;

    void add(uint64_t duration_ns);
    void finalize();  // sorts samples and computes min/max

    uint64_t count() const { return samples.size(); }
    uint64_t min_ns = 0;
    uint64_t max_ns = 0;

    double avg_ns() const;
    double stddev_ns() const;
    uint64_t percentile(double p) const;  // nearest-rank; requires finalize()
    double over_200ms_ratio() const;
};

}  // namespace comm_poc
