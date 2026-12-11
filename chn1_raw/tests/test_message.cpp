#include "message.hpp"
#include "sequence_tracker.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace comm_poc;

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    }
}

void test_message_roundtrip() {
    std::vector<uint8_t> payload(64);
    for (std::size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<uint8_t>(i * 3);
    }
    const auto wire = make_message(7, 1234, 987654321ULL, payload);
    check(wire.size() == kHeaderSize + payload.size(), "wire size");

    DecodedMessage decoded{};
    check(decode_message(wire.data(), wire.size(), decoded) == DecodeStatus::Ok, "decode ok");
    check(decoded.node_id == 7, "node id");
    check(decoded.seq == 1234, "seq");
    check(decoded.timestamp_tx_ns == 987654321ULL, "timestamp");
    check(decoded.payload_len == payload.size(), "payload length");
    check(decoded.payload != nullptr, "payload pointer");
    for (std::size_t i = 0; i < payload.size(); ++i) {
        check(decoded.payload[i] == payload[i], "payload byte");
    }
}

void test_message_zero_payload() {
    const auto wire = make_message(0, 0, 1, {});
    check(wire.size() == kHeaderSize, "empty wire size");
    DecodedMessage decoded{};
    check(decode_message(wire.data(), wire.size(), decoded) == DecodeStatus::Ok,
          "empty decode");
    check(decoded.payload_len == 0, "empty payload length");
}

void test_message_errors() {
    const std::vector<uint8_t> payload = {1, 2, 3, 4, 5};
    auto wire = make_message(3, 9, 100, payload);

    DecodedMessage decoded{};
    check(decode_message(wire.data(), kHeaderSize - 1, decoded) == DecodeStatus::TooShort,
          "short message");

    auto bad_crc = wire;
    bad_crc.back() ^= 0xFF;
    check(decode_message(bad_crc.data(), bad_crc.size(), decoded) == DecodeStatus::BadCrc,
          "bad crc");

    auto bad_magic = wire;
    bad_magic[0] ^= 0xFF;
    check(decode_message(bad_magic.data(), bad_magic.size(), decoded) ==
              DecodeStatus::BadMagic,
          "bad magic");

    auto bad_len = wire;
    bad_len.push_back(0);
    check(decode_message(bad_len.data(), bad_len.size(), decoded) == DecodeStatus::BadLength,
          "trailing byte");
}

void test_sequence_tracker() {
    SequenceTracker tracker;
    check(tracker.observe(0) == SequenceTracker::Observation::First, "first packet");
    check(tracker.expected() == 1 && tracker.lost() == 0, "first counters");

    check(tracker.observe(1) == SequenceTracker::Observation::Accepted, "in order");
    check(tracker.observe(3) == SequenceTracker::Observation::Accepted, "gap");
    check(tracker.expected() == 4 && tracker.unique_received() == 3 && tracker.lost() == 1,
          "gap counters");

    check(tracker.observe(2) == SequenceTracker::Observation::Accepted, "late fill");
    check(tracker.expected() == 4 && tracker.unique_received() == 4 && tracker.lost() == 0,
          "late fill counters");

    check(tracker.observe(3) == SequenceTracker::Observation::Duplicate, "duplicate");
    check(tracker.observe(2) == SequenceTracker::Observation::Duplicate, "duplicate late");
    check(tracker.duplicates() == 2, "duplicate counter");

    check(tracker.observe(5) == SequenceTracker::Observation::Accepted, "new gap");
    check(tracker.expected() == 6 && tracker.unique_received() == 5 && tracker.lost() == 1,
          "new gap counters");
}

void test_sequence_tracker_restart_baseline() {
    SequenceTracker tracker;
    tracker.observe(10);
    tracker.observe(11);
    check(tracker.observe(9) == SequenceTracker::Observation::Accepted, "extend baseline");
    check(tracker.first_seq() == 9, "first extended");
    check(tracker.expected() == 3 && tracker.lost() == 0, "extended expected");
}

}  // namespace

int main() {
    test_message_roundtrip();
    test_message_zero_payload();
    test_message_errors();
    test_sequence_tracker();
    test_sequence_tracker_restart_baseline();

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all comm_poc unit tests passed\n";
    return 0;
}
