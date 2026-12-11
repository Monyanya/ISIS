#pragma once

#include <cstddef>
#include <cstdint>

namespace comm_poc {

// chain_poc wire format, version 1. The chain is deliberately separate from
// the accepted task #1 N x N message format.
//
//   0  magic            u32  0x43484E31 ("CHN1")
//   4  version          u8   1
//   5  type             u8   0=READY, 1=DATA, 2=RESULT2, 3=RESULT3
//   6  source           u8   1..3
//   7  reserved         u8   0
//   8  cycle_id         u32  1-based chain cycle
//  12  payload_len      u16  0..1400
//  14  reserved         u16  0
//  16  timestamp_tx_ns  u64  CLOCK_MONOTONIC, ns
//  24  result_hash      u64  processing result (0 for READY/DATA)
//  32  input_hash       u64  computer2 result folded into RESULT3
//  40  crc32            u32  CRC-32 over header with crc=0 + payload
//  44  payload          ...
constexpr uint32_t kChainMagic = 0x43484E31u;
constexpr uint8_t kChainVersion = 1;
constexpr std::size_t kChainHeaderSize = 44;
constexpr std::size_t kChainMaxPayload = 1400;
constexpr std::size_t kChainMaxDatagram = kChainHeaderSize + kChainMaxPayload;
constexpr uint8_t kMaxChainNodes = 10;

enum class ChainType : uint8_t {
    Ready = 0,
    Data = 1,
    Result = 2,
    Final = 3,
    Abort = 4,
};

const char* chain_type_name(ChainType type);

struct ChainHeader {
    uint32_t magic;
    uint8_t version;
    uint8_t type;
    uint8_t source;
    uint8_t reserved;
    uint32_t cycle_id;
    uint16_t payload_len;
    uint16_t reserved2;
    uint64_t timestamp_tx_ns;
    uint64_t result_hash;
    uint64_t input_hash;
    uint32_t crc32;
} __attribute__((packed));

static_assert(sizeof(ChainHeader) == kChainHeaderSize, "unexpected chain header size");
static_assert(offsetof(ChainHeader, crc32) == 40, "unexpected chain crc offset");

struct DecodedChain {
    ChainType type = ChainType::Ready;
    uint8_t source = 0;
    uint32_t cycle_id = 0;
    uint64_t timestamp_tx_ns = 0;
    uint64_t result_hash = 0;
    uint64_t input_hash = 0;
    uint16_t payload_len = 0;
    const uint8_t* payload = nullptr;
};

enum class ChainDecodeStatus {
    Ok,
    TooShort,
    BadMagic,
    BadVersion,
    BadType,
    BadSource,
    BadLength,
    BadCrc,
};

const char* chain_decode_status_name(ChainDecodeStatus status);

void encode_chain(uint8_t* out, std::size_t capacity, ChainType type, uint8_t source,
                  uint32_t cycle_id, uint64_t timestamp_tx_ns, uint64_t result_hash,
                  uint64_t input_hash, const uint8_t* payload, uint16_t payload_len);

ChainDecodeStatus decode_chain(const uint8_t* data, std::size_t len, DecodedChain& out);

}  // namespace comm_poc
