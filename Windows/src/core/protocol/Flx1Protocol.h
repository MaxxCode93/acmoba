#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fluxcopy::protocol {

inline constexpr std::array<uint8_t, 4> kMagic = {'F', 'L', 'X', '1'};
inline constexpr uint16_t kProtocolVersion = 1;
inline constexpr uint16_t kDefaultPort = 39876;
inline constexpr uint32_t kMaxControlPayload = 16U * 1024U * 1024U;

enum class Role : uint8_t {
    Control = 1,
    DataWorker = 2
};

enum Caps : uint32_t {
    CapXxHash64 = 0x0001,
    CapPartialHash = 0x0002,
    CapRangeResume = 0x0004,
    CapBatchStream = 0x0008,
    CapMtimePreserve = 0x0010,
    CapFileMgmt = 0x0020,
    CapClipboard = 0x0040,
    CapPreallocate = 0x0080,
    CapPcLifecycle = 0x0100,
    AllClientCaps = CapXxHash64 | CapPartialHash | CapRangeResume | CapBatchStream |
                    CapMtimePreserve | CapFileMgmt | CapClipboard | CapPreallocate | CapPcLifecycle
};

enum class Opcode : uint8_t {
    Ping = 0x01,
    ListRoots = 0x02,
    ScanTree = 0x03,
    Stat = 0x04,
    Mkdir = 0x05,
    Delete = 0x06,
    RenameMove = 0x07,
    PartialHash = 0x08,
    FullHash = 0x09,

    PullFile = 0x10,
    PushFile = 0x11,
    PullBatch = 0x12,
    PushBatch = 0x13,

    ClipboardGet = 0x20,
    ClipboardSet = 0x21,
    DeviceMetrics = 0x22,
    MediaScan = 0x23,
    EngineShutdown = 0x24,
    EngineStatus = 0x25
};

constexpr uint8_t responseOpcode(Opcode op) noexcept {
    return static_cast<uint8_t>(static_cast<uint8_t>(op) | 0x80U);
}

enum class Status : uint8_t {
    Ok = 0x00,
    ErrAuth = 0x01,
    ErrUnsupportedVersion = 0x02,
    ErrInvalidRequest = 0x03,
    ErrNotFound = 0x04,
    ErrIo = 0x05,
    ErrAccessDenied = 0x06,
    ErrHashMismatch = 0x07,
    ErrNoSpace = 0x08,
    ReadyForData = 0xFE,
    ErrUnknown = 0xFF
};

enum ScanFlags : uint8_t {
    ScanIncludeHidden = 0x01,
    ScanIncludeJunk = 0x02,
    ScanNonRecursive = 0x04
};

enum PullFlags : uint8_t {
    PullComputeXxHash64 = 0x01
};

enum PushFlags : uint8_t {
    PushVerifyXxHash64 = 0x01,
    PushPreserveMtime = 0x02,
    PushUseTempPart = 0x04,
    PushPreallocate = 0x08,
    PushTriggerMediaScan = 0x10
};

enum PushBatchFlags : uint8_t {
    PushBatchVerifyXxHash64 = 0x01,
    PushBatchPreserveMtime = 0x02,
    PushBatchTriggerMediaScan = 0x04
};

enum class LaunchOrigin : uint8_t {
    None = 0,
    Manual = 1,
    PcAuto = 2
};

struct FrameHeader {
    uint8_t opcode{0};
    uint8_t flags{0};
    uint32_t requestId{0};
    uint32_t payloadLen{0};
};

class BinaryWriter {
public:
    explicit BinaryWriter(size_t reserveBytes = 256);

    BinaryWriter& writeU8(uint8_t v);
    BinaryWriter& writeU16(uint16_t v);
    BinaryWriter& writeU32(uint32_t v);
    BinaryWriter& writeI32(int32_t v);
    BinaryWriter& writeI64(int64_t v);
    BinaryWriter& writeBytes(const void* data, size_t len);
    BinaryWriter& writeStringU16(const std::string& s);
    BinaryWriter& writeStringU32(const std::string& s);

    const std::vector<uint8_t>& buffer() const noexcept { return buf_; }
    std::vector<uint8_t> take() noexcept { return std::move(buf_); }

private:
    std::vector<uint8_t> buf_;
};

class BinaryReader {
public:
    BinaryReader(const uint8_t* data, size_t size) noexcept;
    explicit BinaryReader(const std::vector<uint8_t>& data) noexcept;

    size_t remaining() const noexcept { return size_ - pos_; }

    uint8_t readU8();
    uint16_t readU16();
    uint32_t readU32();
    int32_t readI32();
    int64_t readI64();
    std::string readStringU16();
    std::string readStringU32();
    void readBytes(void* dst, size_t len);

private:
    void require(size_t bytes) const;

    const uint8_t* data_{nullptr};
    size_t size_{0};
    size_t pos_{0};
};

std::vector<uint8_t> encodeFrame(uint8_t opcode, uint8_t flags, uint32_t requestId, const std::vector<uint8_t>& payload);
FrameHeader decodeFrameHeader(const uint8_t* header10);
std::vector<uint8_t> buildHelloPacket(Role role, uint32_t caps, const std::string& clientName, const std::string& pin);

} // namespace fluxcopy::protocol
