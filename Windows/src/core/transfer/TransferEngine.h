#pragma once

#include "core/device/DeviceModels.h"
#include "core/transfer/AdaptiveScheduler.h"
#include "core/transfer/SessionPool.h"
#include "core/transfer/TransferModels.h"
#include "core/transfer/TransferQueueDb.h"

#include <QMutex>
#include <QObject>
#include <QString>
#include <QTimer>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace fluxcopy::app {
class AppConfig;
}

namespace fluxcopy::transfer {

struct ConflictResolution {
    ConflictAction action{ConflictAction::Overwrite};
    bool applyToAll{false};
};

using ConflictCallback = std::function<ConflictResolution(const ConflictPrompt&)>;

class TransferEngine : public QObject {
    Q_OBJECT
public:
    TransferEngine(app::AppConfig* config, TransferQueueDb* db, QObject* parent = nullptr);
    ~TransferEngine() override;

    void configureEndpoint(const device::DeviceEndpoint& endpoint, const QString& pin);
    void setConflictHandler(ConflictCallback handler);

    void enqueueBatch(std::vector<TransferEntry> entries);
    void pause();
    void resume();
    void cancelAll();

    bool isRunning() const noexcept { return running_.load(); }
    bool isPaused() const noexcept { return paused_.load(); }
    QueueSnapshot snapshot() const;
    std::vector<double> speedHistory() const;

signals:
    void snapshotUpdated(fluxcopy::transfer::QueueSnapshot snapshot);
    void conflictDetected(fluxcopy::transfer::ConflictPrompt prompt);
    void transferFinished(bool allSucceeded);

private slots:
    void sampleTelemetry();

private:
    void dispatcherLoop();
    void drainIncomingLocked(std::deque<ScheduledUnit>& pendingUnits);
    void executeUnit(int workerId, const ScheduledUnit& unit, protocol::Flx1Client& client);
    bool executeSinglePull(int workerId, TransferEntry& entry, protocol::Flx1Client& client);
    bool executeSinglePush(int workerId, TransferEntry& entry, protocol::Flx1Client& client);
    bool executeBatchPull(int workerId, ScheduledUnit& unit, protocol::Flx1Client& client);
    bool executeBatchPush(int workerId, ScheduledUnit& unit, protocol::Flx1Client& client);

    ConflictAction resolveConflict(const ConflictPrompt& prompt);
    QString makeUniqueLocalPath(const QString& path) const;
    std::string makeUniqueRemotePath(const std::string& path, protocol::Flx1Client& client) const;
    static int64_t computeLocalPartialHash(const QString& path);

    app::AppConfig* config_{nullptr};
    TransferQueueDb* db_{nullptr};
    SessionPool pool_;

    mutable std::mutex stateMutex_;
    std::mutex conflictMutex_;
    ConflictCallback conflictHandler_;
    ConflictAction stickyConflict_{ConflictAction::Ask};

    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> cancelled_{false};
    std::atomic<bool> shuttingDown_{false};
    std::condition_variable pauseCv_;
    std::mutex pauseMutex_;

    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<std::vector<TransferEntry>> incomingBatches_;
    std::thread dispatcherThread_;
    QTimer telemetryTimer_;

    int totalFiles_{0};
    int completedFiles_{0};
    int failedFiles_{0};
    int64_t totalBytes_{0};
    int64_t transferredBytes_{0};
    std::atomic<int64_t> windowBytes_{0};
    qint64 lastSampleMs_{0};
    double currentCombinedBps_{0.0};

    std::vector<WorkerProgress> workers_;
    std::deque<double> sparklineMbps_;
};

} // namespace fluxcopy::transfer

Q_DECLARE_METATYPE(fluxcopy::transfer::QueueSnapshot)
Q_DECLARE_METATYPE(fluxcopy::transfer::ConflictPrompt)
