#include "message.hpp"

#include <arpa/inet.h>
#include <endian.h>

#include <array>
#include <cstring>
#include <stdexcept>

namespace comm_poc {
namespace {

constexpr uint32_t kCrcInit = 0xFFFFFFFFu;
constexpr uint32_t kCrcPolynomial = 0xEDB88320u;

// Four consecutive IEEE CRC-32 byte steps, precomputed by byte position.
constexpr auto make_crc_tables() {
    std::array<std::array<uint32_t, 256>, 4> tables{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            c = (c & 1u) ? (kCrcPolynomial ^ (c >> 1u)) : (c >> 1u);
        }
        tables[0][i] = c;
    }
    for (std::size_t n = 1; n < tables.size(); ++n) {
        for (std::size_t i = 0; i < 256; ++i) {
            const uint32_t c = tables[n - 1][i];
            tables[n][i] = tables[0][c & 0xffu] ^ (c >> 8u);
        }
    }
    return tables;
}

constexpr auto kCrcTables = make_crc_tables();

uint32_t crc32_update(uint32_t crc, const uint8_t* data, std::size_t len) {
    while (len >= 4) {
        crc = kCrcTables[3][(crc ^ data[0]) & 0xffu] ^
              kCrcTables[2][((crc >> 8u) ^ data[1]) & 0xffu] ^
              kCrcTables[1][((crc >> 16u) ^ data[2]) & 0xffu] ^
              kCrcTables[0][(crc >> 24u) ^ data[3]];
        data += 4;
        len -= 4;
    }
    for (std::size_t i = 0; i < len; ++i) {
        crc = kCrcTables[0][(crc ^ data[i]) & 0xffu] ^ (crc >> 8u);
    }
    return crc;
}

uint32_t message_crc(const uint8_t* data, uint16_t payload_len) {
    uint32_t crc = kCrcInit;
    crc = crc32_update(crc, data, 24);  // up to and including timestamp_tx_ns
    const uint8_t zero[4] = {0, 0, 0, 0};
    crc = crc32_update(crc, zero, sizeof(zero));  // crc32 field is zero during calculation
    crc = crc32_update(crc, data + kHeaderSize, payload_len);
    return crc ^ kCrcInit;
}

}  // namespace

const char* decode_status_name(DecodeStatus status) {
    switch (status) {
        case DecodeStatus::Ok:
            return "ok";
        case DecodeStatus::TooShort:
            return "too_short";
        case DecodeStatus::BadMagic:
            return "bad_magic";
        case DecodeStatus::BadVersion:
            return "bad_version";
        case DecodeStatus::BadLength:
            return "bad_length";
        case DecodeStatus::BadCrc:
            return "bad_crc";
    }
    return "unknown";
}

uint32_t crc32(const uint8_t* data, std::size_t len) {
    return crc32_extend(0, data, len);
}

uint32_t crc32_extend(uint32_t previous, const uint8_t* data, std::size_t len) {
    return crc32_update(previous ^ kCrcInit, data, len) ^ kCrcInit;
}

void encode_message(uint8_t* out, std::size_t capacity, uint8_t node_id, uint32_t seq,
                    uint64_t timestamp_tx_ns, const uint8_t* payload,
                    uint16_t payload_len) {
    if (out == nullptr) {
        throw std::invalid_argument("encode_message: null output buffer");
    }
    if (payload_len > kMaxPayload) {
        throw std::invalid_argument("encode_message: payload too large");
    }
    if (capacity < kHeaderSize + static_cast<std::size_t>(payload_len)) {
        throw std::invalid_argument("encode_message: output buffer too small");
    }
    if (payload_len != 0 && payload == nullptr) {
        throw std::invalid_argument("encode_message: null payload");
    }

    MessageHeader h{};
    h.magic = htonl(kMagic);
    h.version = kVersion;
    h.node_id = node_id;
    h.flags = htons(0);
    h.seq = htonl(seq);
    h.payload_len = htons(payload_len);
    h.reserved = htons(0);
    h.timestamp_tx_ns = htobe64(timestamp_tx_ns);
    h.crc32 = 0;

    std::memcpy(out, &h, kHeaderSize);
    if (payload_len != 0) {
        std::memmove(out + kHeaderSize, payload, payload_len);
    }
    const uint32_t crc = message_crc(out, payload_len);
    const uint32_t crc_be = htonl(crc);
    std::memcpy(out + offsetof(MessageHeader, crc32), &crc_be, sizeof(crc_be));
}

std::vector<uint8_t> make_message(uint8_t node_id, uint32_t seq, uint64_t timestamp_tx_ns,
                                  const std::vector<uint8_t>& payload) {
    if (payload.size() > kMaxPayload) {
        throw std::invalid_argument("make_message: payload too large");
    }
    std::vector<uint8_t> out(kHeaderSize + payload.size());
    encode_message(out.data(), out.size(), node_id, seq, timestamp_tx_ns,
                   payload.empty() ? nullptr : payload.data(),
                   static_cast<uint16_t>(payload.size()));
    return out;
}

DecodeStatus decode_message(const uint8_t* data, std::size_t len, DecodedMessage& out) {
    if (data == nullptr || len < kHeaderSize) {
        return DecodeStatus::TooShort;
    }

    MessageHeader h{};
    std::memcpy(&h, data, kHeaderSize);
    if (ntohl(h.magic) != kMagic) {
        return DecodeStatus::BadMagic;
    }
    if (h.version != kVersion) {
        return DecodeStatus::BadVersion;
    }
    const uint16_t payload_len = ntohs(h.payload_len);
    if (payload_len > kMaxPayload || len != kHeaderSize + static_cast<std::size_t>(payload_len)) {
        return DecodeStatus::BadLength;
    }
    const uint32_t declared_crc = ntohl(h.crc32);
    const uint32_t actual_crc = message_crc(data, payload_len);
    if (declared_crc != actual_crc) {
        return DecodeStatus::BadCrc;
    }

    out.node_id = h.node_id;
    out.flags = ntohs(h.flags);
    out.seq = ntohl(h.seq);
    out.payload_len = payload_len;
    out.timestamp_tx_ns = be64toh(h.timestamp_tx_ns);
    out.payload = data + kHeaderSize;
    return DecodeStatus::Ok;
}

}  // namespace comm_poc
