#pragma once

#include <cstddef>
#include <cstdint>

namespace fluxcopy::crypto {

class XxHash64 {
public:
    explicit XxHash64(uint64_t seed = 0) noexcept;

    void reset(uint64_t seed = 0) noexcept;
    void update(const void* data, size_t length) noexcept;
    uint64_t digest() const noexcept;
    int64_t digestInt64() const noexcept { return static_cast<int64_t>(digest()); }

    static uint64_t hash(const void* data, size_t length, uint64_t seed = 0) noexcept;

private:
    static constexpr uint64_t P1 = 0x9E3779B185EBCA87ULL;
    static constexpr uint64_t P2 = 0xC2B2AE3D27D4EB4FULL;
    static constexpr uint64_t P3 = 0x165667B19E3779F9ULL;
    static constexpr uint64_t P4 = 0x85EBCA77C2B2AE63ULL;
    static constexpr uint64_t P5 = 0x27D4EB2F165667C5ULL;

    static uint64_t rotl64(uint64_t x, int r) noexcept;
    static uint64_t round(uint64_t acc, uint64_t input) noexcept;
    static uint64_t mergeRound(uint64_t acc, uint64_t val) noexcept;
    static uint32_t readU32LE(const uint8_t* p) noexcept;
    static uint64_t readU64LE(const uint8_t* p) noexcept;

    uint64_t seed_{0};
    uint64_t v1_{0};
    uint64_t v2_{0};
    uint64_t v3_{0};
    uint64_t v4_{0};
    uint64_t totalLen_{0};
    uint8_t buffer_[32]{};
    size_t bufferLen_{0};
};

} // namespace fluxcopy::crypto
