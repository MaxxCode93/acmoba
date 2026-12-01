#include "core/crypto/XxHash64.h"

#include <cstring>

namespace fluxcopy::crypto {

XxHash64::XxHash64(uint64_t seed) noexcept {
    reset(seed);
}

void XxHash64::reset(uint64_t seed) noexcept {
    seed_ = seed;
    v1_ = seed + P1 + P2;
    v2_ = seed + P2;
    v3_ = seed;
    v4_ = seed - P1;
    totalLen_ = 0;
    bufferLen_ = 0;
}

uint64_t XxHash64::rotl64(uint64_t x, int r) noexcept {
    return (x << r) | (x >> (64 - r));
}

uint64_t XxHash64::round(uint64_t acc, uint64_t input) noexcept {
    acc += input * P2;
    acc = rotl64(acc, 31);
    return acc * P1;
}

uint64_t XxHash64::mergeRound(uint64_t acc, uint64_t val) noexcept {
    val = round(0, val);
    acc ^= val;
    return acc * P1 + P4;
}

uint32_t XxHash64::readU32LE(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t XxHash64::readU64LE(const uint8_t* p) noexcept {
    return static_cast<uint64_t>(p[0]) |
           (static_cast<uint64_t>(p[1]) << 8) |
           (static_cast<uint64_t>(p[2]) << 16) |
           (static_cast<uint64_t>(p[3]) << 24) |
           (static_cast<uint64_t>(p[4]) << 32) |
           (static_cast<uint64_t>(p[5]) << 40) |
           (static_cast<uint64_t>(p[6]) << 48) |
           (static_cast<uint64_t>(p[7]) << 56);
}

void XxHash64::update(const void* data, size_t length) noexcept {
    if (!data || length == 0) return;

    const auto* ptr = static_cast<const uint8_t*>(data);
    totalLen_ += length;

    if (bufferLen_ > 0) {
        const size_t needed = 32 - bufferLen_;
        if (length < needed) {
            std::memcpy(buffer_ + bufferLen_, ptr, length);
            bufferLen_ += length;
            return;
        }
        std::memcpy(buffer_ + bufferLen_, ptr, needed);
        v1_ = round(v1_, readU64LE(buffer_));
        v2_ = round(v2_, readU64LE(buffer_ + 8));
        v3_ = round(v3_, readU64LE(buffer_ + 16));
        v4_ = round(v4_, readU64LE(buffer_ + 24));
        ptr += needed;
        length -= needed;
        bufferLen_ = 0;
    }

    while (length >= 32) {
        v1_ = round(v1_, readU64LE(ptr));
        v2_ = round(v2_, readU64LE(ptr + 8));
        v3_ = round(v3_, readU64LE(ptr + 16));
        v4_ = round(v4_, readU64LE(ptr + 24));
        ptr += 32;
        length -= 32;
    }

    if (length > 0) {
        std::memcpy(buffer_, ptr, length);
        bufferLen_ = length;
    }
}

uint64_t XxHash64::digest() const noexcept {
    uint64_t h = 0;
    if (totalLen_ >= 32) {
        h = rotl64(v1_, 1) + rotl64(v2_, 7) + rotl64(v3_, 12) + rotl64(v4_, 18);
        h = mergeRound(h, v1_);
        h = mergeRound(h, v2_);
        h = mergeRound(h, v3_);
        h = mergeRound(h, v4_);
    } else {
        h = seed_ + P5;
    }

    h += totalLen_;

    size_t pos = 0;
    while (pos + 8 <= bufferLen_) {
        const uint64_t k1 = round(0, readU64LE(buffer_ + pos));
        h ^= k1;
        h = rotl64(h, 27) * P1 + P4;
        pos += 8;
    }
    while (pos + 4 <= bufferLen_) {
        h ^= static_cast<uint64_t>(readU32LE(buffer_ + pos)) * P1;
        h = rotl64(h, 23) * P2 + P3;
        pos += 4;
    }
    while (pos < bufferLen_) {
        h ^= static_cast<uint64_t>(buffer_[pos]) * P5;
        h = rotl64(h, 11) * P1;
        pos += 1;
    }

    h ^= h >> 33;
    h *= P2;
    h ^= h >> 29;
    h *= P3;
    h ^= h >> 32;
    return h;
}

uint64_t XxHash64::hash(const void* data, size_t length, uint64_t seed) noexcept {
    XxHash64 hasher(seed);
    hasher.update(data, length);
    return hasher.digest();
}

} // namespace fluxcopy::crypto
