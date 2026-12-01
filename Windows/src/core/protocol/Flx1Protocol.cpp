#include "core/protocol/Flx1Protocol.h"

#include <cstring>
#include <stdexcept>

namespace fluxcopy::protocol {

BinaryWriter::BinaryWriter(size_t reserveBytes) {
    buf_.reserve(reserveBytes);
}

BinaryWriter& BinaryWriter::writeU8(uint8_t v) {
    buf_.push_back(v);
    return *this;
}

BinaryWriter& BinaryWriter::writeU16(uint16_t v) {
    buf_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf_.push_back(static_cast<uint8_t>(v & 0xFF));
    return *this;
}

BinaryWriter& BinaryWriter::writeU32(uint32_t v) {
    buf_.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf_.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf_.push_back(static_cast<uint8_t>(v & 0xFF));
    return *this;
}

BinaryWriter& BinaryWriter::writeI32(int32_t v) {
    return writeU32(static_cast<uint32_t>(v));
}

BinaryWriter& BinaryWriter::writeI64(int64_t v) {
    const auto u = static_cast<uint64_t>(v);
    for (int shift = 56; shift >= 0; shift -= 8) {
        buf_.push_back(static_cast<uint8_t>((u >> shift) & 0xFF));
    }
    return *this;
}

BinaryWriter& BinaryWriter::writeBytes(const void* data, size_t len) {
    if (len == 0 || !data) return *this;
    const auto* bytes = static_cast<const uint8_t*>(data);
    buf_.insert(buf_.end(), bytes, bytes + len);
    return *this;
}

BinaryWriter& BinaryWriter::writeStringU16(const std::string& s) {
    if (s.size() > 65535) {
        throw std::invalid_argument("String exceeds uint16 max length");
    }
    writeU16(static_cast<uint16_t>(s.size()));
    return writeBytes(s.data(), s.size());
}

BinaryWriter& BinaryWriter::writeStringU32(const std::string& s) {
    writeU32(static_cast<uint32_t>(s.size()));
    return writeBytes(s.data(), s.size());
}

BinaryReader::BinaryReader(const uint8_t* data, size_t size) noexcept
    : data_(data), size_(size) {}

BinaryReader::BinaryReader(const std::vector<uint8_t>& data) noexcept
    : data_(data.data()), size_(data.size()) {}

void BinaryReader::require(size_t bytes) const {
    if (pos_ + bytes > size_) {
        throw std::runtime_error("Truncated FLX1 binary payload");
    }
}

uint8_t BinaryReader::readU8() {
    require(1);
    return data_[pos_++];
}

uint16_t BinaryReader::readU16() {
    require(2);
    const uint16_t v = (static_cast<uint16_t>(data_[pos_]) << 8) |
                       static_cast<uint16_t>(data_[pos_ + 1]);
    pos_ += 2;
    return v;
}

uint32_t BinaryReader::readU32() {
    require(4);
    const uint32_t v = (static_cast<uint32_t>(data_[pos_]) << 24) |
                       (static_cast<uint32_t>(data_[pos_ + 1]) << 16) |
                       (static_cast<uint32_t>(data_[pos_ + 2]) << 8) |
                       static_cast<uint32_t>(data_[pos_ + 3]);
    pos_ += 4;
    return v;
}

int32_t BinaryReader::readI32() {
    return static_cast<int32_t>(readU32());
}

int64_t BinaryReader::readI64() {
    require(8);
    uint64_t u = 0;
    for (int i = 0; i < 8; ++i) {
        u = (u << 8) | static_cast<uint64_t>(data_[pos_ + i]);
    }
    pos_ += 8;
    return static_cast<int64_t>(u);
}

std::string BinaryReader::readStringU16() {
    const uint16_t len = readU16();
    if (len == 0) return {};
    require(len);
    std::string out(reinterpret_cast<const char*>(data_ + pos_), len);
    pos_ += len;
    return out;
}

std::string BinaryReader::readStringU32() {
    const uint32_t len = readU32();
    if (len == 0) return {};
    if (len > kMaxControlPayload) {
        throw std::runtime_error("String length exceeds maximum control payload");
    }
    require(len);
    std::string out(reinterpret_cast<const char*>(data_ + pos_), len);
    pos_ += len;
    return out;
}

void BinaryReader::readBytes(void* dst, size_t len) {
    if (len == 0) return;
    require(len);
    std::memcpy(dst, data_ + pos_, len);
    pos_ += len;
}

std::vector<uint8_t> encodeFrame(uint8_t opcode, uint8_t flags, uint32_t requestId, const std::vector<uint8_t>& payload) {
    BinaryWriter w(10 + payload.size());
    w.writeU8(opcode)
        .writeU8(flags)
        .writeU32(requestId)
        .writeU32(static_cast<uint32_t>(payload.size()))
        .writeBytes(payload.data(), payload.size());
    return w.take();
}

FrameHeader decodeFrameHeader(const uint8_t* h) {
    FrameHeader out;
    out.opcode = h[0];
    out.flags = h[1];
    out.requestId = (static_cast<uint32_t>(h[2]) << 24) |
                    (static_cast<uint32_t>(h[3]) << 16) |
                    (static_cast<uint32_t>(h[4]) << 8) |
                    static_cast<uint32_t>(h[5]);
    out.payloadLen = (static_cast<uint32_t>(h[6]) << 24) |
                     (static_cast<uint32_t>(h[7]) << 16) |
                     (static_cast<uint32_t>(h[8]) << 8) |
                     static_cast<uint32_t>(h[9]);
    if (out.payloadLen > kMaxControlPayload) {
        throw std::runtime_error("Frame payload exceeds maximum allowed size");
    }
    return out;
}

std::vector<uint8_t> buildHelloPacket(Role role, uint32_t caps, const std::string& clientName, const std::string& pin) {
    BinaryWriter w(64 + clientName.size() + pin.size());
    w.writeBytes(kMagic.data(), kMagic.size())
        .writeU16(kProtocolVersion)
        .writeU8(static_cast<uint8_t>(role))
        .writeU32(caps)
        .writeStringU16(clientName)
        .writeStringU16(pin);
    return w.take();
}

} // namespace fluxcopy::protocol
