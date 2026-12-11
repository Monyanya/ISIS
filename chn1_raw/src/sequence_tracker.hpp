#pragma once

#include <array>
#include <cstdint>

namespace comm_poc {

// Tracks per-source sequence numbers and detects duplicates / losses.
//
// Loss is defined as: (highest_seq - first_seq + 1) - unique_received.
// Packets older than kWindow behind the highest sequence are ignored (counted
// as "stale"); this bounds memory and is enough for a proof of concept.
class SequenceTracker {
public:
    enum class Observation { First, Accepted, Duplicate, Stale };

    Observation observe(uint32_t seq) {
        if (!initialized_) {
            initialized_ = true;
            first_ = seq;
            highest_ = seq;
            bits_.fill(0);
            set_bit(seq);
            unique_ = 1;
            return Observation::First;
        }

        const uint32_t ahead = seq - highest_;
        if (ahead != 0 && ahead < 0x80000000u) {
            // New highest sequence. Clear slots that the ring buffer reuses.
            if (ahead >= kWindow) {
                bits_.fill(0);
            } else {
                for (uint32_t k = 1; k <= ahead; ++k) {
                    clear_bit(highest_ + k);
                }
            }
            highest_ = seq;
            set_bit(seq);
            ++unique_;
            return Observation::Accepted;
        }

        if (seq == highest_) {
            if (test_bit(seq)) {
                ++duplicates_;
                return Observation::Duplicate;
            }
            set_bit(seq);
            ++unique_;
            ++out_of_order_;
            return Observation::Accepted;
        }

        const uint32_t age = highest_ - seq;  // seq is behind highest_
        if (age >= kWindow) {
            ++stale_;
            return Observation::Stale;
        }
        if (test_bit(seq)) {
            ++duplicates_;
            return Observation::Duplicate;
        }
        set_bit(seq);
        ++unique_;
        ++out_of_order_;

        // A delayed packet may precede the current baseline; extend it.
        if ((seq - first_) >= 0x80000000u) {
            first_ = seq;
        }
        return Observation::Accepted;
    }

    bool initialized() const { return initialized_; }
    uint32_t first_seq() const { return first_; }
    uint32_t highest_seq() const { return highest_; }

    // True when this exact seq is present in the recent tracking window.
    // Used by timing_poc to decide whether a source has delivered iteration k.
    bool contains(uint32_t seq) const {
        if (!initialized_) {
            return false;
        }
        if (seq == highest_) {
            return test_bit(seq);
        }
        const uint32_t ahead = seq - highest_;
        if (ahead != 0 && ahead < 0x80000000u) {
            return false;  // source has not reached this seq yet
        }
        const uint32_t age = highest_ - seq;
        if (age >= kWindow) {
            return false;
        }
        return test_bit(seq);
    }

    uint64_t unique_received() const { return unique_; }
    uint64_t expected() const {
        return initialized_ ? static_cast<uint64_t>(highest_ - first_) + 1u : 0;
    }
    uint64_t lost() const {
        const uint64_t exp = expected();
        return exp > unique_ ? exp - unique_ : 0;
    }
    uint64_t duplicates() const { return duplicates_; }
    uint64_t stale() const { return stale_; }
    uint64_t out_of_order() const { return out_of_order_; }

private:
    static constexpr uint32_t kWindow = 1u << 16;  // bits (8 KiB per source)
    static constexpr uint32_t kMask = kWindow - 1;

    void set_bit(uint32_t seq) {
        const uint32_t bit = seq & kMask;
        bits_[bit >> 6] |= (uint64_t{1} << (bit & 63u));
    }
    void clear_bit(uint32_t seq) {
        const uint32_t bit = seq & kMask;
        bits_[bit >> 6] &= ~(uint64_t{1} << (bit & 63u));
    }
    bool test_bit(uint32_t seq) const {
        const uint32_t bit = seq & kMask;
        return (bits_[bit >> 6] & (uint64_t{1} << (bit & 63u))) != 0;
    }

    bool initialized_ = false;
    uint32_t first_ = 0;
    uint32_t highest_ = 0;
    std::array<uint64_t, kWindow / 64> bits_{};
    uint64_t unique_ = 0;
    uint64_t duplicates_ = 0;
    uint64_t stale_ = 0;
    uint64_t out_of_order_ = 0;
};

}  // namespace comm_poc
