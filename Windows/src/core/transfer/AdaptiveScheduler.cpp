#include "core/transfer/AdaptiveScheduler.h"

#include <algorithm>

namespace fluxcopy::transfer {

std::vector<ScheduledUnit> AdaptiveScheduler::buildSchedule(
    const std::vector<TransferEntry>& entries,
    const SchedulerConfig& config) {
    std::vector<ScheduledUnit> units;
    if (entries.empty()) return units;

    std::vector<TransferEntry> large;
    std::vector<TransferEntry> medium;
    std::vector<TransferEntry> smallPull;
    std::vector<TransferEntry> smallPush;

    for (const auto& entry : entries) {
        if (entry.sizeBytes >= config.largeFileThresholdBytes) {
            large.push_back(entry);
        } else if (entry.sizeBytes < config.smallBatchThresholdBytes) {
            if (entry.direction == Direction::PullToPc) {
                smallPull.push_back(entry);
            } else {
                smallPush.push_back(entry);
            }
        } else {
            medium.push_back(entry);
        }
    }

    auto flushBatches = [&](std::vector<TransferEntry>& pool, Direction dir) {
        ScheduledUnit current;
        current.lane = LaneKind::SmallBatch;
        current.direction = dir;
        for (const auto& e : pool) {
            const bool overFiles = current.entries.size() >= config.maxBatchFiles;
            const bool overBytes = !current.entries.empty() &&
                                   (current.totalBytes + e.sizeBytes > config.maxBatchBytes);
            if (overFiles || overBytes) {
                units.push_back(std::move(current));
                current = ScheduledUnit{};
                current.lane = LaneKind::SmallBatch;
                current.direction = dir;
            }
            current.totalBytes += e.sizeBytes;
            current.entries.push_back(e);
        }
        if (!current.entries.empty()) {
            units.push_back(std::move(current));
        }
    };

    std::sort(large.begin(), large.end(), [](const auto& a, const auto& b) {
        return a.sizeBytes > b.sizeBytes;
    });
    for (const auto& e : large) {
        ScheduledUnit u;
        u.lane = LaneKind::LargeStream;
        u.direction = e.direction;
        u.totalBytes = e.sizeBytes;
        u.entries.push_back(e);
        units.push_back(std::move(u));
    }

    flushBatches(smallPull, Direction::PullToPc);
    flushBatches(smallPush, Direction::PushToPhone);

    for (const auto& e : medium) {
        ScheduledUnit u;
        u.lane = LaneKind::MediumParallel;
        u.direction = e.direction;
        u.totalBytes = e.sizeBytes;
        u.entries.push_back(e);
        units.push_back(std::move(u));
    }

    return units;
}

} // namespace fluxcopy::transfer
