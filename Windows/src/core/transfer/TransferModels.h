#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fluxcopy::transfer {

enum class Direction : uint8_t {
    PullToPc = 0,
    PushToPhone = 1
};

enum class TaskState : uint8_t {
    Queued = 0,
    Running = 1,
    Paused = 2,
    Completed = 3,
    Failed = 4,
    Skipped = 5,
    Cancelled = 6
};

enum class ConflictAction : uint8_t {
    Ask = 0,
    SkipIdentical = 1,
    Overwrite = 2,
    Rename = 3
};

enum class LaneKind : uint8_t {
    SmallBatch = 0,
    MediumParallel = 1,
    LargeStream = 2
};

struct TransferEntry {
    int64_t id{0};
    std::string jobId;
    std::string deviceId;
    Direction direction{Direction::PullToPc};
    std::string sourcePath;
    std::string destPath;
    int64_t sizeBytes{0};
    int64_t transferredBytes{0};
    int64_t mtimeMs{0};
    TaskState state{TaskState::Queued};
    bool hashVerified{false};
    std::string errorMessage;
};

struct ScheduledUnit {
    LaneKind lane{LaneKind::MediumParallel};
    Direction direction{Direction::PullToPc};
    std::vector<TransferEntry> entries;
    int64_t totalBytes{0};
};

struct SchedulerConfig {
    int64_t smallBatchThresholdBytes{2LL * 1024LL * 1024LL};
    int64_t largeFileThresholdBytes{64LL * 1024LL * 1024LL};
    size_t maxBatchFiles{64};
    int64_t maxBatchBytes{16LL * 1024LL * 1024LL};
};

struct WorkerProgress {
    int workerId{0};
    std::string label;
    std::string tag;
    bool isBatch{false};
    int64_t bytesTransferred{0};
    int64_t totalBytes{0};
    double bytesPerSec{0.0};
    int etaSeconds{0};
    bool active{false};
};

struct QueueSnapshot {
    int totalFiles{0};
    int completedFiles{0};
    int failedFiles{0};
    int activeFiles{0};
    int64_t totalBytes{0};
    int64_t transferredBytes{0};
    double combinedBytesPerSec{0.0};
    int etaSeconds{0};
    bool paused{false};
    bool running{false};
    std::vector<WorkerProgress> workers;
    std::vector<TransferEntry> recentHistory;
    std::vector<TransferEntry> failedItems;
};

struct ConflictPrompt {
    std::string fileName;
    std::string sourcePath;
    std::string destPath;
    int64_t sizeBytes{0};
    bool identicalHash{false};
};

} // namespace fluxcopy::transfer
