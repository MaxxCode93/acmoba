#include "core/transfer/TransferQueueDb.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace fluxcopy::transfer {

TransferQueueDb::TransferQueueDb()
    : connectionName_(QStringLiteral("fluxcopy_db_") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

TransferQueueDb::~TransferQueueDb() {
    close();
}

bool TransferQueueDb::open(const QString& dbPath) {
    QMutexLocker lock(&mutex_);
    if (opened_) return true;

    QDir().mkpath(QFileInfo(dbPath).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
    db.setDatabaseName(dbPath);
    if (!db.open()) return false;

    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL;"));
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
    opened_ = true;
    return true;
}

void TransferQueueDb::close() {
    QMutexLocker lock(&mutex_);
    if (!opened_) return;
    {
        QSqlDatabase db = QSqlDatabase::database(connectionName_, false);
        if (db.isOpen()) db.close();
    }
    QSqlDatabase::removeDatabase(connectionName_);
    opened_ = false;
}

int64_t TransferQueueDb::insertTask(const TransferEntry& entry) {
    QMutexLocker lock(&mutex_);
    if (!opened_) return 0;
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
    if (!q.exec()) return 0;
    return q.lastInsertId().toLongLong();
}

void TransferQueueDb::updateProgress(int64_t taskId, int64_t transferredBytes, TaskState state) {
    if (taskId <= 0) return;
    QMutexLocker lock(&mutex_);
    if (!opened_) return;
    QSqlQuery q(QSqlDatabase::database(connectionName_));
    q.prepare(QStringLiteral(
        "UPDATE transfer_tasks SET transferred_bytes = ?, state = ?, updated_at = strftime('%s','now') WHERE id = ?"));
    q.addBindValue(static_cast<qint64>(transferredBytes));
    q.addBindValue(static_cast<int>(state));
    q.addBindValue(static_cast<qint64>(taskId));
    q.exec();
}

void TransferQueueDb::markCompleted(int64_t taskId, int64_t bytes, bool verified) {
    if (taskId <= 0) return;
    QMutexLocker lock(&mutex_);
    if (!opened_) return;
    QSqlQuery q(QSqlDatabase::database(connectionName_));
    q.prepare(QStringLiteral(
        "UPDATE transfer_tasks SET transferred_bytes = ?, state = ?, hash_verified = ?, "
        "error_message = '', updated_at = strftime('%s','now') WHERE id = ?"));
    q.addBindValue(static_cast<qint64>(bytes));
    q.addBindValue(static_cast<int>(TaskState::Completed));
    q.addBindValue(verified ? 1 : 0);
    q.addBindValue(static_cast<qint64>(taskId));
    q.exec();
}

void TransferQueueDb::markFailed(int64_t taskId, const QString& error) {
    if (taskId <= 0) return;
    QMutexLocker lock(&mutex_);
    if (!opened_) return;
    QSqlQuery q(QSqlDatabase::database(connectionName_));
    q.prepare(QStringLiteral(
        "UPDATE transfer_tasks SET state = ?, error_message = ?, updated_at = strftime('%s','now') WHERE id = ?"));
    q.addBindValue(static_cast<int>(TaskState::Failed));
    q.addBindValue(error);
    q.addBindValue(static_cast<qint64>(taskId));
    q.exec();
}

static TransferEntry readRow(const QSqlQuery& q) {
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

std::vector<TransferEntry> TransferQueueDb::pendingTasks(const QString& deviceId) {
    QMutexLocker lock(&mutex_);
    std::vector<TransferEntry> out;
    if (!opened_) return out;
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
    return out;
}

std::vector<TransferEntry> TransferQueueDb::recentHistory(int limit) {
    QMutexLocker lock(&mutex_);
    std::vector<TransferEntry> out;
    if (!opened_) return out;
    QSqlQuery q(QSqlDatabase::database(connectionName_));
    q.prepare(QStringLiteral(
        "SELECT id, job_id, device_id, direction, source_path, dest_path, size_bytes, "
        "transferred_bytes, mtime_ms, state, hash_verified, error_message "
        "FROM transfer_tasks WHERE state = 3 ORDER BY id DESC LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) out.push_back(readRow(q));
    }
    return out;
}

std::vector<TransferEntry> TransferQueueDb::failedTasks(int limit) {
    QMutexLocker lock(&mutex_);
    std::vector<TransferEntry> out;
    if (!opened_) return out;
    QSqlQuery q(QSqlDatabase::database(connectionName_));
    q.prepare(QStringLiteral(
        "SELECT id, job_id, device_id, direction, source_path, dest_path, size_bytes, "
        "transferred_bytes, mtime_ms, state, hash_verified, error_message "
        "FROM transfer_tasks WHERE state = 4 ORDER BY id DESC LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) out.push_back(readRow(q));
    }
    return out;
}

void TransferQueueDb::clearHistory() {
    QMutexLocker lock(&mutex_);
    if (!opened_) return;
    QSqlQuery q(QSqlDatabase::database(connectionName_));
    q.exec(QStringLiteral("DELETE FROM transfer_tasks WHERE state IN (3, 4, 5, 6);"));
}

} // namespace fluxcopy::transfer
