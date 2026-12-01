#pragma once

#include "core/transfer/TransferModels.h"

#include <QMutex>
#include <QString>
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
    QString connectionName_;
    QMutex mutex_;
    bool opened_{false};
};

} // namespace fluxcopy::transfer
