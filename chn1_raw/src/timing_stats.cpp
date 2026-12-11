#include "timing_stats.hpp"

#include <algorithm>
#include <cmath>

namespace comm_poc {

void TimingStats::add(uint64_t duration_ns) {
    samples.push_back(duration_ns);
    sum_ns += static_cast<long double>(duration_ns);
    sum_sq_ns += static_cast<long double>(duration_ns) *
                 static_cast<long double>(duration_ns);
    if (duration_ns > kBudget200msNs) {
        ++over_200ms_count;
    }
}

void TimingStats::finalize() {
    if (samples.empty()) {
        min_ns = 0;
        max_ns = 0;
        return;
    }
    std::sort(samples.begin(), samples.end());
    min_ns = samples.front();
    max_ns = samples.back();
}

double TimingStats::avg_ns() const {
    if (samples.empty()) {
        return 0.0;
    }
    return static_cast<double>(sum_ns / static_cast<long double>(samples.size()));
}

double TimingStats::stddev_ns() const {
    if (samples.empty()) {
        return 0.0;
    }
    const long double n = static_cast<long double>(samples.size());
    const long double mean = sum_ns / n;
    const long double variance = sum_sq_ns / n - mean * mean;
    return static_cast<double>(std::sqrt(std::max(0.0L, variance)));
}

uint64_t TimingStats::percentile(double p) const {
    if (samples.empty()) {
        return 0;
    }
    if (p <= 0.0) {
        return samples.front();
    }
    if (p >= 1.0) {
        return samples.back();
    }
    const std::size_t n = samples.size();
    std::size_t rank = static_cast<std::size_t>(std::ceil(p * static_cast<double>(n)));
    if (rank == 0) {
        rank = 1;
    }
    if (rank > n) {
        rank = n;
    }
    return samples[rank - 1];
}

double TimingStats::over_200ms_ratio() const {
    if (samples.empty()) {
        return 0.0;
    }
    return static_cast<double>(over_200ms_count) / static_cast<double>(samples.size());
}

}  // namespace comm_poc
