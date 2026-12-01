#include "core/transfer/TransferQueueDb.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <future>

namespace fluxcopy::transfer {

namespace {

TransferEntry readRow(const QSqlQuery& q) {
    TransferEntry e;
    e.id = q.value(0).toLongLong();
    e.jobId = q.value(1).toString().toStdString();
    e.deviceId = q.value(2).toString().toStdString();
    e.direction = static_cast<Direction>(q.value(3).toInt());
    e.sourcePath = q.value(4).toString().toStdString();
    e.destPath = q.value(5).toString().toStdString();
    e.sizeBytes = q.value(6).toLongLong();
    e.transferredBytes = q.value(7).toLongLong();
    e.mtimeMs = q.value(8).toLongLong();
    e.state = static_cast<TaskState>(q.value(9).toInt());
    e.hashVerified = q.value(10).toInt() != 0;
    e.errorMessage = q.value(11).toString().toStdString();
    return e;
}

std::vector<TransferEntry> queryHistoryRows(const QString& connName, int stateVal, int limit) {
    std::vector<TransferEntry> out;
    QSqlQuery q(QSqlDatabase::database(connName));
    q.prepare(QStringLiteral(
        "SELECT id, job_id, device_id, direction, source_path, dest_path, size_bytes, "
        "transferred_bytes, mtime_ms, state, hash_verified, error_message "
        "FROM transfer_tasks WHERE state = ? ORDER BY id DESC LIMIT ?"));
    q.addBindValue(stateVal);
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) out.push_back(readRow(q));
    }
    return out;
}

} // namespace

TransferQueueDb::TransferQueueDb()
    : connectionName_(QStringLiteral("fluxcopy_db_") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

TransferQueueDb::~TransferQueueDb() {
    close();
}

bool TransferQueueDb::open(const QString& dbPath) {
    if (opened_.load()) return true;
    stopRequested_.store(false);

    std::promise<bool> openPromise;
    auto openFuture = openPromise.get_future();
    dbThread_ = std::thread(&TransferQueueDb::dbLoop, this, dbPath, std::ref(openPromise));
    const bool ok = openFuture.get();
    if (!ok && dbThread_.joinable()) {
        dbThread_.join();
    }
    opened_.store(ok);
    return ok;
}

void TransferQueueDb::close() {
    if (!dbThread_.joinable()) {
        opened_.store(false);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        stopRequested_.store(true);
    }
    queueCv_.notify_all();
    dbThread_.join();
    opened_.store(false);
}

void TransferQueueDb::enqueueTask(std::function<void()> fn) {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (stopRequested_.load()) return;
        taskQueue_.push_back(std::move(fn));
    }
    queueCv_.notify_one();
}

void TransferQueueDb::dbLoop(const QString& dbPath, std::promise<bool>& openPromise) {
    QDir().mkpath(QFileInfo(dbPath).absolutePath());
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
        db.setDatabaseName(dbPath);
        ok = db.open();
        if (ok) {
            QSqlQuery q(db);
            q.exec(QStringLiteral("PRAGMA journal_mode=WAL;"));
            q.exec(QStringLiteral("PRAGMA synchronous=NORMAL;"));
            q.exec(QStringLiteral("PRAGMA busy_timeout=5000;"));
            q.exec(QStringLiteral(
                "CREATE TABLE IF NOT EXISTS transfer_tasks ("
                "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                "job_id TEXT,"
                "device_id TEXT,"
                "direction INTEGER,"
                "source_path TEXT,"
                "dest_path TEXT,"
                "size_bytes INTEGER,"
                "transferred_bytes INTEGER,"
                "mtime_ms INTEGER,"
                "state INTEGER,"
                "hash_verified INTEGER,"
                "error_message TEXT,"
                "updated_at INTEGER DEFAULT (strftime('%s','now'))"
                ");"));

            auto hist = queryHistoryRows(connectionName_, 3, 40);
            auto fail = queryHistoryRows(connectionName_, 4, 40);
            std::lock_guard<std::mutex> lock(cacheMutex_);
            historyCache_ = std::move(hist);
            failedCache_ = std::move(fail);
        }
    }
    openPromise.set_value(ok);
    if (!ok) {
        QSqlDatabase::removeDatabase(connectionName_);
        return;
    }

    while (true) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [this]() {
                return !taskQueue_.empty() || stopRequested_.load();
            });
            if (taskQueue_.empty() && stopRequested_.load()) {
                break;
            }
            task = std::move(taskQueue_.front());
            taskQueue_.pop_front();
        }
        if (task) task();
    }

    {
        QSqlDatabase db = QSqlDatabase::database(connectionName_, false);
        if (db.isOpen()) db.close();
    }
    QSqlDatabase::removeDatabase(connectionName_);
}

int64_t TransferQueueDb::insertTask(const TransferEntry& entry) {
    if (!opened_.load()) return 0;
    auto prom = std::make_shared<std::promise<int64_t>>();
    auto fut = prom->get_future();
    enqueueTask([this, entry, prom]() {
        QSqlDatabase db = QSqlDatabase::database(connectionName_);
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "INSERT INTO transfer_tasks (job_id, device_id, direction, source_path, dest_path, "
            "size_bytes, transferred_bytes, mtime_ms, state, hash_verified, error_message) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
        q.addBindValue(QString::fromStdString(entry.jobId));
        q.addBindValue(QString::fromStdString(entry.deviceId));
        q.addBindValue(static_cast<int>(entry.direction));
        q.addBindValue(QString::fromStdString(entry.sourcePath));
        q.addBindValue(QString::fromStdString(entry.destPath));
        q.addBindValue(static_cast<qint64>(entry.sizeBytes));
        q.addBindValue(static_cast<qint64>(entry.transferredBytes));
        q.addBindValue(static_cast<qint64>(entry.mtimeMs));
        q.addBindValue(static_cast<int>(entry.state));
        q.addBindValue(entry.hashVerified ? 1 : 0);
        q.addBindValue(QString::fromStdString(entry.errorMessage));
        if (!q.exec()) {
            prom->set_value(0);
            return;
        }
        prom->set_value(q.lastInsertId().toLongLong());
    });
    return fut.get();
}

void TransferQueueDb::updateProgress(int64_t taskId, int64_t transferredBytes, TaskState state) {
    if (taskId <= 0 || !opened_.load()) return;
    enqueueTask([this, taskId, transferredBytes, state]() {
        QSqlQuery q(QSqlDatabase::database(connectionName_));
        q.prepare(QStringLiteral(
            "UPDATE transfer_tasks SET transferred_bytes = ?, state = ?, updated_at = strftime('%s','now') WHERE id = ?"));
        q.addBindValue(static_cast<qint64>(transferredBytes));
        q.addBindValue(static_cast<int>(state));
        q.addBindValue(static_cast<qint64>(taskId));
        q.exec();
    });
}

void TransferQueueDb::markCompleted(int64_t taskId, int64_t bytes, bool verified) {
    if (taskId <= 0 || !opened_.load()) return;
    enqueueTask([this, taskId, bytes, verified]() {
        QSqlQuery q(QSqlDatabase::database(connectionName_));
        q.prepare(QStringLiteral(
            "UPDATE transfer_tasks SET transferred_bytes = ?, state = ?, hash_verified = ?, "
            "error_message = '', updated_at = strftime('%s','now') WHERE id = ?"));
        q.addBindValue(static_cast<qint64>(bytes));
        q.addBindValue(static_cast<int>(TaskState::Completed));
        q.addBindValue(verified ? 1 : 0);
        q.addBindValue(static_cast<qint64>(taskId));
        q.exec();

        auto hist = queryHistoryRows(connectionName_, 3, 40);
        std::lock_guard<std::mutex> lock(cacheMutex_);
        historyCache_ = std::move(hist);
    });
}

void TransferQueueDb::markFailed(int64_t taskId, const QString& error) {
    if (taskId <= 0 || !opened_.load()) return;
    enqueueTask([this, taskId, error]() {
        QSqlQuery q(QSqlDatabase::database(connectionName_));
        q.prepare(QStringLiteral(
            "UPDATE transfer_tasks SET state = ?, error_message = ?, updated_at = strftime('%s','now') WHERE id = ?"));
        q.addBindValue(static_cast<int>(TaskState::Failed));
        q.addBindValue(error);
        q.addBindValue(static_cast<qint64>(taskId));
        q.exec();

        auto fail = queryHistoryRows(connectionName_, 4, 40);
        std::lock_guard<std::mutex> lock(cacheMutex_);
        failedCache_ = std::move(fail);
    });
}

std::vector<TransferEntry> TransferQueueDb::pendingTasks(const QString& deviceId) {
    if (!opened_.load()) return {};
    auto prom = std::make_shared<std::promise<std::vector<TransferEntry>>>();
    auto fut = prom->get_future();
    enqueueTask([this, deviceId, prom]() {
        std::vector<TransferEntry> out;
        QSqlQuery q(QSqlDatabase::database(connectionName_));
        if (deviceId.isEmpty()) {
            q.prepare(QStringLiteral(
                "SELECT id, job_id, device_id, direction, source_path, dest_path, size_bytes, "
                "transferred_bytes, mtime_ms, state, hash_verified, error_message "
                "FROM transfer_tasks WHERE state IN (0, 1, 2) ORDER BY id ASC"));
        } else {
            q.prepare(QStringLiteral(
                "SELECT id, job_id, device_id, direction, source_path, dest_path, size_bytes, "
                "transferred_bytes, mtime_ms, state, hash_verified, error_message "
                "FROM transfer_tasks WHERE device_id = ? AND state IN (0, 1, 2) ORDER BY id ASC"));
            q.addBindValue(deviceId);
        }
        if (q.exec()) {
            while (q.next()) out.push_back(readRow(q));
        }
        prom->set_value(std::move(out));
    });
    return fut.get();
}

std::vector<TransferEntry> TransferQueueDb::recentHistory(int limit) {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    if (static_cast<int>(historyCache_.size()) <= limit) return historyCache_;
    return {historyCache_.begin(), historyCache_.begin() + limit};
}

std::vector<TransferEntry> TransferQueueDb::failedTasks(int limit) {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    if (static_cast<int>(failedCache_.size()) <= limit) return failedCache_;
    return {failedCache_.begin(), failedCache_.begin() + limit};
}

void TransferQueueDb::clearHistory() {
    if (!opened_.load()) return;
    enqueueTask([this]() {
        QSqlQuery q(QSqlDatabase::database(connectionName_));
        q.exec(QStringLiteral("DELETE FROM transfer_tasks WHERE state IN (3, 4, 5, 6);"));
        std::lock_guard<std::mutex> lock(cacheMutex_);
        historyCache_.clear();
        failedCache_.clear();
    });
}

} // namespace fluxcopy::transfer
