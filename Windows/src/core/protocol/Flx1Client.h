#pragma once

#include "core/device/DeviceModels.h"
#include "core/protocol/Flx1Protocol.h"

#include <QString>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class QTcpSocket;

namespace fluxcopy::protocol {

struct WelcomeInfo {
    uint32_t serverCaps{0};
    uint8_t recommendedWorkers{4};
    uint32_t ioBufferBytes{1048576};
    uint16_t sdkInt{0};
    int64_t totalStorageBytes{0};
    int64_t freeStorageBytes{0};
    std::string deviceName;
};

struct StatResult {
    Status status{Status::ErrUnknown};
    uint8_t entryType{0};
    int64_t sizeBytes{0};
    int64_t mtimeMs{0};
    bool canRead{false};
    bool canWrite{false};
};

struct PartialHashResult {
    Status status{Status::ErrUnknown};
    int64_t sizeBytes{0};
    int64_t mtimeMs{0};
    int64_t xxhash64{0};
};

struct DeviceMetricsResult {
    bool ok{false};
    uint8_t batteryPercent{0};
    bool isCharging{false};
    double batteryTempC{0.0};
    int64_t freeStorageBytes{0};
    uint16_t activeWorkers{0};
    int64_t rxBytesPerSec{0};
    int64_t txBytesPerSec{0};
};

struct EngineStatusResult {
    bool ok{false};
    LaunchOrigin launchOrigin{LaunchOrigin::None};
    uint16_t port{0};
    uint16_t activeWorkers{0};
};

struct EngineShutdownResult {
    bool ok{false};
    bool willShutdown{false};
    LaunchOrigin launchOrigin{LaunchOrigin::None};
};

using ProgressCallback = std::function<void(int64_t deltaBytes)>;
using BatchItemCallback = std::function<void(size_t index, bool ok, int64_t bytes, const std::string& error)>;

class Flx1Client {
public:
    Flx1Client();
    ~Flx1Client();

    Flx1Client(const Flx1Client&) = delete;
    Flx1Client& operator=(const Flx1Client&) = delete;

    bool connectAndHandshake(
        const QString& host,
        uint16_t port,
        Role role,
        const QString& clientName,
        const QString& pin,
        int timeoutMs = 8000);

    void disconnect();
    bool isConnected() const;

    const WelcomeInfo& welcome() const noexcept { return welcome_; }
    const QString& lastError() const noexcept { return lastError_; }
    Status lastStatus() const noexcept { return lastStatus_; }

    bool ping(int64_t& outRttMs);
    bool listRoots(std::vector<device::StorageVolume>& outVolumes);
    bool scanTree(const std::string& remotePath, uint8_t flags, std::vector<device::RemoteFileEntry>& outEntries);
    StatResult stat(const std::string& remotePath);
    bool mkdir(const std::string& remotePath);
    bool remove(const std::string& remotePath, bool recursive, uint32_t* outDeletedCount = nullptr);
    bool renameMove(const std::string& srcPath, const std::string& dstPath, bool overwrite);
    PartialHashResult partialHash(const std::string& remotePath);
    bool fullHash(const std::string& remotePath, int64_t& outSize, int64_t& outHash);

    bool pullFile(
        const std::string& remotePath,
        const QString& localPath,
        int64_t offset,
        int64_t length,
        bool verifyXxHash,
        bool preserveMtime,
        const ProgressCallback& onProgress,
        const std::atomic<bool>& cancelFlag);

    bool pushFile(
        const QString& localPath,
        const std::string& remotePath,
        int64_t offset,
        bool verifyXxHash,
        bool preserveMtime,
        bool useTempPart,
        bool preallocate,
        bool triggerMediaScan,
        const ProgressCallback& onProgress,
        const std::atomic<bool>& cancelFlag);

    bool pullBatch(
        const std::vector<std::string>& remotePaths,
        const std::vector<QString>& localPaths,
        bool preserveMtime,
        const ProgressCallback& onProgress,
        const BatchItemCallback& onItemDone,
        const std::atomic<bool>& cancelFlag);

    bool pushBatch(
        const std::vector<QString>& localPaths,
        const std::vector<std::string>& remotePaths,
        bool verifyXxHash,
        bool preserveMtime,
        bool triggerMediaScan,
        const ProgressCallback& onProgress,
        const BatchItemCallback& onItemDone,
        const std::atomic<bool>& cancelFlag);

    bool clipboardGet(QString& outText);
    bool clipboardSet(const QString& text);
    DeviceMetricsResult deviceMetrics();
    bool mediaScan(const std::vector<std::string>& remotePaths);
    EngineShutdownResult engineShutdown(bool force);
    EngineStatusResult engineStatus();

private:
    bool writeAll(const void* data, int64_t len);
    bool readAll(void* dst, int64_t len, int timeoutMs = 15000);
    bool sendFrame(Opcode op, uint8_t flags, const std::vector<uint8_t>& payload);
    bool readFrame(FrameHeader& outHeader, std::vector<uint8_t>& outPayload, int timeoutMs = 15000);
    bool setLocalFileMtime(const QString& localPath, int64_t mtimeMs);

    std::unique_ptr<QTcpSocket> socket_;
    WelcomeInfo welcome_;
    QString lastError_;
    Status lastStatus_{Status::Ok};
    uint32_t nextReqId_{0};
};

} // namespace fluxcopy::protocol
