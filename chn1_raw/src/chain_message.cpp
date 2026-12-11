#include "chain_message.hpp"

#include "message.hpp"

#include <cstring>
#include <stdexcept>

namespace comm_poc {

const char* chain_type_name(ChainType type) {
    switch (type) {
        case ChainType::Ready: return "READY";
        case ChainType::Data: return "DATA";
        case ChainType::Result: return "RESULT";
        case ChainType::Final: return "FINAL";
        case ChainType::Abort: return "ABORT";
    }
    return "UNKNOWN";
}

const char* chain_decode_status_name(ChainDecodeStatus status) {
    switch (status) {
        case ChainDecodeStatus::Ok: return "ok";
        case ChainDecodeStatus::TooShort: return "too_short";
        case ChainDecodeStatus::BadMagic: return "bad_magic";
        case ChainDecodeStatus::BadVersion: return "bad_version";
        case ChainDecodeStatus::BadType: return "bad_type";
        case ChainDecodeStatus::BadSource: return "bad_source";
        case ChainDecodeStatus::BadLength: return "bad_length";
        case ChainDecodeStatus::BadCrc: return "bad_crc";
    }
    return "unknown";
}

void encode_chain(uint8_t* out, std::size_t capacity, ChainType type, uint8_t source,
                  uint32_t cycle_id, uint64_t timestamp_tx_ns, uint64_t result_hash,
                  uint64_t input_hash, const uint8_t* payload, uint16_t payload_len) {
    if (out == nullptr || source < 1 || source > kMaxChainNodes ||
        payload_len > kChainMaxPayload ||
        capacity < kChainHeaderSize + static_cast<std::size_t>(payload_len)) {
        throw std::invalid_argument("encode_chain: invalid argument");
    }
    if (payload_len > 0 && payload == nullptr) {
        throw std::invalid_argument("encode_chain: null payload");
    }
    ChainHeader header{};
    header.magic = kChainMagic;
    header.version = kChainVersion;
    header.type = static_cast<uint8_t>(type);
    header.source = source;
    header.reserved = 0;
    header.cycle_id = cycle_id;
    header.payload_len = payload_len;
    header.reserved2 = 0;
    header.timestamp_tx_ns = timestamp_tx_ns;
    header.result_hash = result_hash;
    header.input_hash = input_hash;
    header.crc32 = 0;
    std::memcpy(out, &header, sizeof(header));
    if (payload_len > 0) {
        std::memcpy(out + kChainHeaderSize, payload, payload_len);
    }
    const uint32_t crc = crc32(out, kChainHeaderSize + payload_len);
    std::memcpy(out + offsetof(ChainHeader, crc32), &crc, sizeof(crc));
}

ChainDecodeStatus decode_chain(const uint8_t* data, std::size_t len, DecodedChain& out) {
    if (data == nullptr || len < kChainHeaderSize) {
        return ChainDecodeStatus::TooShort;
    }
    ChainHeader header{};
    std::memcpy(&header, data, sizeof(header));
    if (header.magic != kChainMagic) {
        return ChainDecodeStatus::BadMagic;
    }
    if (header.version != kChainVersion) {
        return ChainDecodeStatus::BadVersion;
    }
    if (header.type > static_cast<uint8_t>(ChainType::Abort)) {
        return ChainDecodeStatus::BadType;
    }
    if (header.source < 1 || header.source > kMaxChainNodes) {
        return ChainDecodeStatus::BadSource;
    }
    if (header.payload_len > kChainMaxPayload ||
        len < kChainHeaderSize + static_cast<std::size_t>(header.payload_len)) {
        return ChainDecodeStatus::BadLength;
    }
    const uint32_t expected_crc = header.crc32;
    header.crc32 = 0;
    const uint32_t header_crc = crc32(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    if (crc32_extend(header_crc, data + kChainHeaderSize, header.payload_len) != expected_crc) {
        return ChainDecodeStatus::BadCrc;
    }
    out.type = static_cast<ChainType>(header.type);
    out.source = header.source;
    out.cycle_id = header.cycle_id;
    out.timestamp_tx_ns = header.timestamp_tx_ns;
    out.result_hash = header.result_hash;
    out.input_hash = header.input_hash;
    out.payload_len = header.payload_len;
    out.payload = data + kChainHeaderSize;
    return ChainDecodeStatus::Ok;
}

}  // namespace comm_poc
