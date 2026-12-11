#include "sequence_tracker.hpp"
#include "timing_stats.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

using namespace comm_poc;

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    }
}

void test_timing_stats() {
    TimingStats stats;
    for (uint64_t value : {10ULL, 20ULL, 30ULL, 40ULL, 50ULL}) {
        stats.add(value);
    }
    stats.add(200000001ULL);
    stats.finalize();

    check(stats.count() == 6, "count");
    check(stats.min_ns == 10, "min");
    check(stats.max_ns == 200000001, "max");
    check(std::fabs(stats.avg_ns() - (10.0 + 20.0 + 30.0 + 40.0 + 50.0 + 200000001.0) / 6.0) <
              0.01,
          "avg");
    check(stats.percentile(0.50) == 30, "p50");   // sorted: 10,20,30,40,50,200000001
    check(stats.percentile(0.95) == 200000001, "p95");
    check(stats.percentile(0.99) == 200000001, "p99");
    check(stats.over_200ms_count == 1, "over count");
    check(std::fabs(stats.over_200ms_ratio() - 1.0 / 6.0) < 1e-12, "over ratio");
    check(stats.stddev_ns() > 0.0, "stddev");
}

void test_empty_stats() {
    TimingStats stats;
    stats.finalize();
    check(stats.count() == 0, "empty count");
    check(stats.min_ns == 0 && stats.max_ns == 0, "empty min/max");
    check(stats.avg_ns() == 0.0 && stats.stddev_ns() == 0.0, "empty avg/stddev");
    check(stats.percentile(0.99) == 0, "empty percentile");
    check(stats.over_200ms_ratio() == 0.0, "empty ratio");
}

void test_contains() {
    SequenceTracker tracker;
    tracker.observe(0);
    tracker.observe(1);
    tracker.observe(3);
    check(tracker.contains(0), "contains 0");
    check(tracker.contains(1), "contains 1");
    check(!tracker.contains(2), "does not contain 2");
    check(tracker.contains(3), "contains 3");
    check(!tracker.contains(4), "does not contain 4");
    tracker.observe(2);
    check(tracker.contains(2), "contains late 2");
}

}  // namespace

int main() {
    test_timing_stats();
    test_empty_stats();
    test_contains();
    if (failures != 0) {
        std::cerr << failures << " timing test(s) failed\n";
        return 1;
    }
    std::cout << "all timing tests passed\n";
    return 0;
}
