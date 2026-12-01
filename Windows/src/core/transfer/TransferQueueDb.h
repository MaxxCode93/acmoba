#pragma once

#include "core/transfer/TransferModels.h"

#include <QString>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

namespace fluxcopy::transfer {

class TransferQueueDb {
public:
    TransferQueueDb();
    ~TransferQueueDb();

    bool open(const QString& dbPath);
    void close();

    int64_t insertTask(const TransferEntry& entry);
    void updateProgress(int64_t taskId, int64_t transferredBytes, TaskState state);
    void markCompleted(int64_t taskId, int64_t bytes, bool verified);
    void markFailed(int64_t taskId, const QString& error);

    std::vector<TransferEntry> pendingTasks(const QString& deviceId = {});
    std::vector<TransferEntry> recentHistory(int limit = 100);
    std::vector<TransferEntry> failedTasks(int limit = 100);
    void clearHistory();

private:
    void dbLoop(const QString& dbPath, std::promise<bool>& openPromise);
    void enqueueTask(std::function<void()> fn);

    QString connectionName_;
    std::atomic<bool> opened_{false};
    std::atomic<bool> stopRequested_{false};

    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<std::function<void()>> taskQueue_;
    std::thread dbThread_;

    std::mutex cacheMutex_;
    std::vector<TransferEntry> historyCache_;
    std::vector<TransferEntry> failedCache_;
};

} // namespace fluxcopy::transfer
