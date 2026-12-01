#include "core/transfer/TransferEngine.h"

#include "app/AppConfig.h"
#include "core/crypto/XxHash64.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <algorithm>
#include <chrono>

namespace fluxcopy::transfer {

TransferEngine::TransferEngine(app::AppConfig* config, TransferQueueDb* db, QObject* parent)
    : QObject(parent), config_(config), db_(db) {
    connect(&telemetryTimer_, &QTimer::timeout, this, &TransferEngine::sampleTelemetry);
    sparklineMbps_.assign(24, 0.0);
}

TransferEngine::~TransferEngine() {
    shuttingDown_.store(true);
    cancelAll();
    queueCv_.notify_all();
    if (dispatcherThread_.joinable()) {
        dispatcherThread_.join();
    }
}

void TransferEngine::configureEndpoint(const device::DeviceEndpoint& endpoint, const QString& pin) {
    pool_.configure(endpoint, pin);
}

void TransferEngine::setConflictHandler(ConflictCallback handler) {
    std::lock_guard<std::mutex> lock(conflictMutex_);
    conflictHandler_ = std::move(handler);
}

void TransferEngine::enqueueBatch(std::vector<TransferEntry> entries) {
    if (entries.empty()) return;

    int64_t batchBytes = 0;
    for (const auto& e : entries) {
        batchBytes += e.sizeBytes;
    }

    {
        std::lock_guard<std::mutex> qlock(queueMutex_);
        std::lock_guard<std::mutex> slock(stateMutex_);

        if (!running_.load()) {
            totalFiles_ = 0;
            completedFiles_ = 0;
            failedFiles_ = 0;
            totalBytes_ = 0;
            transferredBytes_ = 0;
            stickyConflict_ = ConflictAction::Ask;
            windowBytes_.store(0);
            currentCombinedBps_ = 0.0;
            lastSampleMs_ = QDateTime::currentMSecsSinceEpoch();
            cancelled_.store(false);
            paused_.store(false);
        }

        totalFiles_ += static_cast<int>(entries.size());
        totalBytes_ += batchBytes;
        running_.store(true);
        incomingBatches_.push_back(std::move(entries));
    }

    if (!dispatcherThread_.joinable()) {
        dispatcherThread_ = std::thread(&TransferEngine::dispatcherLoop, this);
    }
    if (!telemetryTimer_.isActive()) {
        telemetryTimer_.start(350);
    }
    queueCv_.notify_all();
}

void TransferEngine::pause() {
    paused_.store(true);
}

void TransferEngine::resume() {
    paused_.store(false);
    pauseCv_.notify_all();
}

void TransferEngine::cancelAll() {
    {
        std::lock_guard<std::mutex> qlock(queueMutex_);
        incomingBatches_.clear();
    }
    cancelled_.store(true);
    paused_.store(false);
    pauseCv_.notify_all();
    queueCv_.notify_all();
}

void TransferEngine::sampleTelemetry() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 dtMs = std::max<qint64>(1, now - lastSampleMs_);
    lastSampleMs_ = now;

    const int64_t delta = windowBytes_.exchange(0);
    currentCombinedBps_ = (static_cast<double>(delta) * 1000.0) / static_cast<double>(dtMs);
    const double mbps = currentCombinedBps_ / (1024.0 * 1024.0);

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        sparklineMbps_.push_back(mbps);
        while (sparklineMbps_.size() > 36) sparklineMbps_.pop_front();
    }
    emit snapshotUpdated(snapshot());
}

QueueSnapshot TransferEngine::snapshot() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    QueueSnapshot s;
    s.totalFiles = totalFiles_;
    s.completedFiles = completedFiles_;
    s.failedFiles = failedFiles_;
    s.totalBytes = totalBytes_;
    s.transferredBytes = transferredBytes_;
    s.combinedBytesPerSec = currentCombinedBps_;
    s.paused = paused_.load();
    s.running = running_.load();
    s.workers = workers_;

    int active = 0;
    for (const auto& w : workers_) {
        if (w.active) ++active;
    }
    s.activeFiles = active;

    if (currentCombinedBps_ > 1.0 && totalBytes_ > transferredBytes_) {
        s.etaSeconds = static_cast<int>(static_cast<double>(totalBytes_ - transferredBytes_) / currentCombinedBps_);
    }
    if (db_) {
        s.recentHistory = db_->recentHistory(40);
        s.failedItems = db_->failedTasks(40);
    }
    return s;
}

std::vector<double> TransferEngine::speedHistory() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return {sparklineMbps_.begin(), sparklineMbps_.end()};
}

void TransferEngine::drainIncomingLocked(std::deque<ScheduledUnit>& pendingUnits) {
    while (!incomingBatches_.empty()) {
        auto batch = std::move(incomingBatches_.front());
        incomingBatches_.pop_front();
        for (auto& e : batch) {
            if (db_) e.id = db_->insertTask(e);
        }
        SchedulerConfig scfg;
        scfg.smallBatchThresholdBytes = config_->burstThresholdBytes();
        auto units = AdaptiveScheduler::buildSchedule(batch, scfg);
        for (auto& u : units) {
            pendingUnits.push_back(std::move(u));
        }
    }
}

void TransferEngine::dispatcherLoop() {
    while (!shuttingDown_.load()) {
        std::deque<ScheduledUnit> pendingUnits;
        {
            std::unique_lock<std::mutex> qlock(queueMutex_);
            queueCv_.wait(qlock, [this]() {
                return !incomingBatches_.empty() || shuttingDown_.load();
            });
            if (shuttingDown_.load()) break;
            drainIncomingLocked(pendingUnits);
        }

        if (pendingUnits.empty()) {
            running_.store(false);
            continue;
        }

        const int workerCount = std::clamp(config_->parallelWorkers(), 1, 16);
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            workers_.assign(static_cast<size_t>(workerCount), WorkerProgress{});
            for (int i = 0; i < workerCount; ++i) {
                workers_[static_cast<size_t>(i)].workerId = i + 1;
            }
        }

        while (!shuttingDown_.load() && !cancelled_.load()) {
            std::vector<std::thread> threads;
            threads.reserve(static_cast<size_t>(workerCount));

            for (int i = 0; i < workerCount; ++i) {
                threads.emplace_back([this, i, &pendingUnits]() {
                    QString err;
                    auto client = pool_.openWorkerClient(err);
                    if (!client) return;

                    while (!cancelled_.load(std::memory_order_relaxed) &&
                           !shuttingDown_.load(std::memory_order_relaxed)) {
                        if (paused_.load(std::memory_order_relaxed)) {
                            std::unique_lock<std::mutex> plock(pauseMutex_);
                            pauseCv_.wait(plock, [this]() {
                                return !paused_.load() || cancelled_.load() || shuttingDown_.load();
                            });
                            if (cancelled_.load() || shuttingDown_.load()) break;
                        }

                        ScheduledUnit unit;
                        {
                            std::lock_guard<std::mutex> ql(queueMutex_);
                            drainIncomingLocked(pendingUnits);
                            if (pendingUnits.empty()) break;
                            unit = std::move(pendingUnits.front());
                            pendingUnits.pop_front();
                        }

                        if (!client->isConnected()) {
                            client = pool_.openWorkerClient(err);
                            if (!client) break;
                        }
                        executeUnit(i, unit, *client);
                    }
                });
            }

            for (auto& t : threads) {
                if (t.joinable()) t.join();
            }

            std::lock_guard<std::mutex> ql(queueMutex_);
            drainIncomingLocked(pendingUnits);
            if (pendingUnits.empty() || cancelled_.load() || shuttingDown_.load()) {
                pendingUnits.clear();
                running_.store(false);
                break;
            }
        }

        if (shuttingDown_.load()) break;

        QMetaObject::invokeMethod(&telemetryTimer_, "stop", Qt::QueuedConnection);
        const bool ok = (failedFiles_ == 0 && !cancelled_.load());
        emit snapshotUpdated(snapshot());
        emit transferFinished(ok);
    }
}

void TransferEngine::executeUnit(int workerIdx, const ScheduledUnit& unit, protocol::Flx1Client& client) {
    ScheduledUnit mutableUnit = unit;
    if (mutableUnit.lane == LaneKind::SmallBatch && mutableUnit.entries.size() > 1) {
        if (mutableUnit.direction == Direction::PullToPc) {
            executeBatchPull(workerIdx, mutableUnit, client);
        } else {
            executeBatchPush(workerIdx, mutableUnit, client);
        }
        return;
    }

    for (auto& entry : mutableUnit.entries) {
        if (cancelled_.load()) break;
        if (entry.direction == Direction::PullToPc) {
            executeSinglePull(workerIdx, entry, client);
        } else {
            executeSinglePush(workerIdx, entry, client);
        }
    }
}

bool TransferEngine::executeSinglePull(int workerIdx, TransferEntry& entry, protocol::Flx1Client& client) {
    QString destPath = QString::fromStdString(entry.destPath);
    const QFileInfo dstInfo(destPath);
    if (dstInfo.exists()) {
        const bool sameSize = dstInfo.size() == entry.sizeBytes;
        bool identical = false;
        if (sameSize) {
            const auto rHash = client.partialHash(entry.sourcePath);
            if (rHash.status == protocol::Status::Ok) {
                identical = (computeLocalPartialHash(destPath) == rHash.xxhash64);
            }
        }
        ConflictPrompt prompt;
        prompt.fileName = dstInfo.fileName().toStdString();
        prompt.sourcePath = entry.sourcePath;
        prompt.destPath = entry.destPath;
        prompt.sizeBytes = entry.sizeBytes;
        prompt.identicalHash = identical;

        const ConflictAction action = resolveConflict(prompt);
        if (action == ConflictAction::SkipIdentical && identical) {
            std::lock_guard<std::mutex> lock(stateMutex_);
            ++completedFiles_;
            transferredBytes_ += entry.sizeBytes;
            if (db_) db_->markCompleted(entry.id, entry.sizeBytes, true);
            return true;
        }
        if (action == ConflictAction::Rename) {
            destPath = makeUniqueLocalPath(destPath);
        }
    }

    int64_t offset = 0;
    const QString partPath = destPath + QStringLiteral(".fluxcopy.part");
    QFileInfo partInfo(partPath);
    if (partInfo.exists() && partInfo.size() > 0 && partInfo.size() < entry.sizeBytes) {
        offset = partInfo.size();
    }

    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    int64_t workerBytes = offset;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        auto& w = workers_[static_cast<size_t>(workerIdx)];
        w.active = true;
        w.isBatch = false;
        w.tag = "PULL_FILE";
        w.label = QFileInfo(destPath).fileName().toStdString();
        w.bytesTransferred = offset;
        w.totalBytes = entry.sizeBytes;
    }

    const bool ok = client.pullFile(
        entry.sourcePath,
        destPath,
        offset,
        -1,
        config_->verifyXxHash64(),
        config_->preserveMtime(),
        [this, workerIdx, t0, &workerBytes, &entry](int64_t delta) {
            windowBytes_.fetch_add(delta, std::memory_order_relaxed);
            workerBytes += delta;
            const qint64 dt = std::max<qint64>(1, QDateTime::currentMSecsSinceEpoch() - t0);
            const double bps = (static_cast<double>(workerBytes) * 1000.0) / static_cast<double>(dt);
            std::lock_guard<std::mutex> lock(stateMutex_);
            transferredBytes_ += delta;
            auto& w = workers_[static_cast<size_t>(workerIdx)];
            w.bytesTransferred = workerBytes;
            w.bytesPerSec = bps;
            if (bps > 1.0 && entry.sizeBytes > workerBytes) {
                w.etaSeconds = static_cast<int>(static_cast<double>(entry.sizeBytes - workerBytes) / bps);
            }
        },
        cancelled_);

    std::lock_guard<std::mutex> lock(stateMutex_);
    workers_[static_cast<size_t>(workerIdx)].active = false;
    if (ok) {
        ++completedFiles_;
        if (db_) db_->markCompleted(entry.id, entry.sizeBytes, config_->verifyXxHash64());
    } else {
        ++failedFiles_;
        if (db_) db_->markFailed(entry.id, client.lastError());
    }
    return ok;
}

bool TransferEngine::executeSinglePush(int workerIdx, TransferEntry& entry, protocol::Flx1Client& client) {
    const QString localPath = QString::fromStdString(entry.sourcePath);
    std::string remotePath = entry.destPath;

    const auto st = client.stat(remotePath);
    if (st.status == protocol::Status::Ok && st.entryType == 1) {
        bool identical = false;
        if (st.sizeBytes == entry.sizeBytes) {
            const auto rHash = client.partialHash(remotePath);
            if (rHash.status == protocol::Status::Ok) {
                identical = (computeLocalPartialHash(localPath) == rHash.xxhash64);
            }
        }
        ConflictPrompt prompt;
        prompt.fileName = QFileInfo(localPath).fileName().toStdString();
        prompt.sourcePath = entry.sourcePath;
        prompt.destPath = remotePath;
        prompt.sizeBytes = entry.sizeBytes;
        prompt.identicalHash = identical;

        const ConflictAction action = resolveConflict(prompt);
        if (action == ConflictAction::SkipIdentical && identical) {
            std::lock_guard<std::mutex> lock(stateMutex_);
            ++completedFiles_;
            transferredBytes_ += entry.sizeBytes;
            if (db_) db_->markCompleted(entry.id, entry.sizeBytes, true);
            return true;
        }
        if (action == ConflictAction::Rename) {
            remotePath = makeUniqueRemotePath(remotePath, client);
        }
    }

    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    int64_t workerBytes = 0;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        auto& w = workers_[static_cast<size_t>(workerIdx)];
        w.active = true;
        w.isBatch = false;
        w.tag = "PUSH_FILE";
        w.label = QFileInfo(localPath).fileName().toStdString();
        w.bytesTransferred = 0;
        w.totalBytes = entry.sizeBytes;
    }

    const bool ok = client.pushFile(
        localPath,
        remotePath,
        0,
        config_->verifyXxHash64(),
        config_->preserveMtime(),
        true,
        true,
        true,
        [this, workerIdx, t0, &workerBytes, &entry](int64_t delta) {
            windowBytes_.fetch_add(delta, std::memory_order_relaxed);
            workerBytes += delta;
            const qint64 dt = std::max<qint64>(1, QDateTime::currentMSecsSinceEpoch() - t0);
            const double bps = (static_cast<double>(workerBytes) * 1000.0) / static_cast<double>(dt);
            std::lock_guard<std::mutex> lock(stateMutex_);
            transferredBytes_ += delta;
            auto& w = workers_[static_cast<size_t>(workerIdx)];
            w.bytesTransferred = workerBytes;
            w.bytesPerSec = bps;
            if (bps > 1.0 && entry.sizeBytes > workerBytes) {
                w.etaSeconds = static_cast<int>(static_cast<double>(entry.sizeBytes - workerBytes) / bps);
            }
        },
        cancelled_);

    std::lock_guard<std::mutex> lock(stateMutex_);
    workers_[static_cast<size_t>(workerIdx)].active = false;
    if (ok) {
        ++completedFiles_;
        if (db_) db_->markCompleted(entry.id, entry.sizeBytes, config_->verifyXxHash64());
    } else {
        ++failedFiles_;
        if (db_) db_->markFailed(entry.id, client.lastError());
    }
    return ok;
}

bool TransferEngine::executeBatchPull(int workerIdx, ScheduledUnit& unit, protocol::Flx1Client& client) {
    std::vector<std::string> remotePaths;
    std::vector<QString> localPaths;
    remotePaths.reserve(unit.entries.size());
    localPaths.reserve(unit.entries.size());
    for (const auto& e : unit.entries) {
        remotePaths.push_back(e.sourcePath);
        localPaths.push_back(QString::fromStdString(e.destPath));
    }

    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    int64_t workerBytes = 0;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        auto& w = workers_[static_cast<size_t>(workerIdx)];
        w.active = true;
        w.isBatch = true;
        w.tag = "PULL_BATCH";
        w.label = "Batch · " + std::to_string(unit.entries.size()) + " archivos pequeños";
        w.bytesTransferred = 0;
        w.totalBytes = unit.totalBytes;
    }

    const bool ok = client.pullBatch(
        remotePaths,
        localPaths,
        config_->preserveMtime(),
        [this, workerIdx, t0, &workerBytes, &unit](int64_t delta) {
            windowBytes_.fetch_add(delta, std::memory_order_relaxed);
            workerBytes += delta;
            const qint64 dt = std::max<qint64>(1, QDateTime::currentMSecsSinceEpoch() - t0);
            const double bps = (static_cast<double>(workerBytes) * 1000.0) / static_cast<double>(dt);
            std::lock_guard<std::mutex> lock(stateMutex_);
            transferredBytes_ += delta;
            auto& w = workers_[static_cast<size_t>(workerIdx)];
            w.bytesTransferred = workerBytes;
            w.bytesPerSec = bps;
            if (bps > 1.0 && unit.totalBytes > workerBytes) {
                w.etaSeconds = static_cast<int>(static_cast<double>(unit.totalBytes - workerBytes) / bps);
            }
        },
        [this, &unit](size_t idx, bool itemOk, int64_t bytes, const std::string& err) {
            std::lock_guard<std::mutex> lock(stateMutex_);
            if (itemOk) {
                ++completedFiles_;
                if (db_ && idx < unit.entries.size()) db_->markCompleted(unit.entries[idx].id, bytes, true);
            } else {
                ++failedFiles_;
                if (db_ && idx < unit.entries.size()) db_->markFailed(unit.entries[idx].id, QString::fromStdString(err));
            }
        },
        cancelled_);

    std::lock_guard<std::mutex> lock(stateMutex_);
    workers_[static_cast<size_t>(workerIdx)].active = false;
    return ok;
}

bool TransferEngine::executeBatchPush(int workerIdx, ScheduledUnit& unit, protocol::Flx1Client& client) {
    std::vector<QString> localPaths;
    std::vector<std::string> remotePaths;
    localPaths.reserve(unit.entries.size());
    remotePaths.reserve(unit.entries.size());
    for (const auto& e : unit.entries) {
        localPaths.push_back(QString::fromStdString(e.sourcePath));
        remotePaths.push_back(e.destPath);
    }

    const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
    int64_t workerBytes = 0;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        auto& w = workers_[static_cast<size_t>(workerIdx)];
        w.active = true;
        w.isBatch = true;
        w.tag = "PUSH_BATCH";
        w.label = "Batch · " + std::to_string(unit.entries.size()) + " archivos pequeños";
        w.bytesTransferred = 0;
        w.totalBytes = unit.totalBytes;
    }

    const bool ok = client.pushBatch(
        localPaths,
        remotePaths,
        config_->verifyXxHash64(),
        config_->preserveMtime(),
        true,
        [this, workerIdx, t0, &workerBytes, &unit](int64_t delta) {
            windowBytes_.fetch_add(delta, std::memory_order_relaxed);
            workerBytes += delta;
            const qint64 dt = std::max<qint64>(1, QDateTime::currentMSecsSinceEpoch() - t0);
            const double bps = (static_cast<double>(workerBytes) * 1000.0) / static_cast<double>(dt);
            std::lock_guard<std::mutex> lock(stateMutex_);
            transferredBytes_ += delta;
            auto& w = workers_[static_cast<size_t>(workerIdx)];
            w.bytesTransferred = workerBytes;
            w.bytesPerSec = bps;
            if (bps > 1.0 && unit.totalBytes > workerBytes) {
                w.etaSeconds = static_cast<int>(static_cast<double>(unit.totalBytes - workerBytes) / bps);
            }
        },
        [this, &unit](size_t idx, bool itemOk, int64_t bytes, const std::string& err) {
            std::lock_guard<std::mutex> lock(stateMutex_);
            if (itemOk) {
                ++completedFiles_;
                if (db_ && idx < unit.entries.size()) db_->markCompleted(unit.entries[idx].id, bytes, config_->verifyXxHash64());
            } else {
                ++failedFiles_;
                if (db_ && idx < unit.entries.size()) db_->markFailed(unit.entries[idx].id, QString::fromStdString(err));
            }
        },
        cancelled_);

    std::lock_guard<std::mutex> lock(stateMutex_);
    workers_[static_cast<size_t>(workerIdx)].active = false;
    return ok;
}

ConflictAction TransferEngine::resolveConflict(const ConflictPrompt& prompt) {
    std::lock_guard<std::mutex> lock(conflictMutex_);
    if (stickyConflict_ != ConflictAction::Ask) {
        return stickyConflict_;
    }
    if (!conflictHandler_) {
        return prompt.identicalHash ? ConflictAction::SkipIdentical : ConflictAction::Overwrite;
    }
    const ConflictResolution res = conflictHandler_(prompt);
    if (res.applyToAll) {
        stickyConflict_ = res.action;
    }
    return res.action;
}

QString TransferEngine::makeUniqueLocalPath(const QString& path) const {
    const QFileInfo fi(path);
    const QString dir = fi.absolutePath();
    const QString base = fi.completeBaseName();
    const QString ext = fi.suffix().isEmpty() ? QString() : QStringLiteral(".") + fi.suffix();
    for (int i = 1; i < 9999; ++i) {
        const QString cand = QStringLiteral("%1/%2 (%3)%4").arg(dir, base).arg(i).arg(ext);
        if (!QFileInfo::exists(cand)) return cand;
    }
    return path;
}

std::string TransferEngine::makeUniqueRemotePath(const std::string& path, protocol::Flx1Client& client) const {
    const QString qPath = QString::fromStdString(path);
    const QFileInfo fi(qPath);
    const QString dir = fi.path();
    const QString base = fi.completeBaseName();
    const QString ext = fi.suffix().isEmpty() ? QString() : QStringLiteral(".") + fi.suffix();
    for (int i = 1; i < 9999; ++i) {
        const std::string cand = QStringLiteral("%1/%2 (%3)%4").arg(dir, base).arg(i).arg(ext).toStdString();
        if (client.stat(cand).status == protocol::Status::ErrNotFound) return cand;
    }
    return path;
}

int64_t TransferEngine::computeLocalPartialHash(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const int64_t size = f.size();
    crypto::XxHash64 hasher;
    constexpr int64_t kSample = 64LL * 1024LL;
    if (size <= kSample * 2) {
        const QByteArray all = f.readAll();
        hasher.update(all.constData(), static_cast<size_t>(all.size()));
    } else {
        const QByteArray head = f.read(kSample);
        hasher.update(head.constData(), static_cast<size_t>(head.size()));
        f.seek(size - kSample);
        const QByteArray tail = f.read(kSample);
        hasher.update(tail.constData(), static_cast<size_t>(tail.size()));
    }
    uint8_t sizeBe[8]{};
    const auto u = static_cast<uint64_t>(size);
    for (int i = 0; i < 8; ++i) {
        sizeBe[i] = static_cast<uint8_t>((u >> ((7 - i) * 8)) & 0xFF);
    }
    hasher.update(sizeBe, 8);
    return hasher.digestInt64();
}

} // namespace fluxcopy::transfer
