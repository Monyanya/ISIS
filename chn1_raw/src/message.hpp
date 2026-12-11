#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace comm_poc {

// Wire format, version 1. All multi-byte fields are in network byte order.
//
//   0  magic            u32  0x434D5031 ("CMP1")
//   4  version          u8   1
//   5  node_id          u8   0..9
//   6  flags            u16  reserved, must be 0
//   8  seq              u32  per-source sequence number
//  12  payload_len      u16  0..1400
//  14  reserved         u16  must be 0
//  16  timestamp_tx_ns  u64  CLOCK_MONOTONIC, nanoseconds
//  24  crc32            u32  CRC-32 (IEEE 802.3) over header with crc=0 + payload
//  28  payload          ...
constexpr uint32_t kMagic = 0x434D5031u;
constexpr uint8_t kVersion = 1;
constexpr std::size_t kHeaderSize = 28;
constexpr std::size_t kMaxPayload = 1400;
constexpr std::size_t kMaxDatagram = kHeaderSize + kMaxPayload;

struct MessageHeader {
    uint32_t magic;
    uint8_t version;
    uint8_t node_id;
    uint16_t flags;
    uint32_t seq;
    uint16_t payload_len;
    uint16_t reserved;
    uint64_t timestamp_tx_ns;
    uint32_t crc32;
} __attribute__((packed));

static_assert(sizeof(MessageHeader) == kHeaderSize, "unexpected message header size");
static_assert(offsetof(MessageHeader, crc32) == 24, "unexpected crc32 offset");

enum class DecodeStatus {
    Ok,
    TooShort,
    BadMagic,
    BadVersion,
    BadLength,
    BadCrc,
};

const char* decode_status_name(DecodeStatus status);

struct DecodedMessage {
    uint8_t node_id = 0;
    uint16_t flags = 0;
    uint32_t seq = 0;
    uint16_t payload_len = 0;
    uint64_t timestamp_tx_ns = 0;
    const uint8_t* payload = nullptr;
};

uint32_t crc32_extend(uint32_t previous, const uint8_t* data, std::size_t len);
uint32_t crc32(const uint8_t* data, std::size_t len);

// Writes the header and payload into `out` (capacity must be >= kHeaderSize + payload_len).
// `payload` may point to out + kHeaderSize; the function handles that case.
void encode_message(uint8_t* out, std::size_t capacity, uint8_t node_id, uint32_t seq,
                    uint64_t timestamp_tx_ns, const uint8_t* payload,
                    uint16_t payload_len);

// Convenience wrapper used by tests.
std::vector<uint8_t> make_message(uint8_t node_id, uint32_t seq, uint64_t timestamp_tx_ns,
                                  const std::vector<uint8_t>& payload);

DecodeStatus decode_message(const uint8_t* data, std::size_t len, DecodedMessage& out);

}  // namespace comm_poc
