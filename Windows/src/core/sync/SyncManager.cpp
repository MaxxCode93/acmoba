#include "core/sync/SyncManager.h"

#include "core/protocol/Flx1Client.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHostInfo>

namespace fluxcopy::sync {

std::vector<transfer::TransferEntry> SyncManager::planProfileSync(
    const SyncProfile& profile,
    const QString& host,
    uint16_t port,
    const QString& pin,
    const QString& deviceId,
    QString& outError) {
    std::vector<transfer::TransferEntry> plan;

    protocol::Flx1Client client;
    if (!client.connectAndHandshake(host, port, protocol::Role::Control,
                                    QHostInfo::localHostName(), pin, 6000)) {
        outError = client.lastError();
        return plan;
    }

    const QString jobId = QStringLiteral("sync_%1_%2")
                              .arg(profile.id)
                              .arg(QDateTime::currentSecsSinceEpoch());

    if (profile.direction == SyncDirection::PhoneToPc) {
        uint8_t flags = 0;
        if (!profile.excludeHidden) flags |= protocol::ScanIncludeHidden;
        if (!profile.excludeJunk) flags |= protocol::ScanIncludeJunk;

        std::vector<device::RemoteFileEntry> entries;
        if (!client.scanTree(profile.remotePath.toStdString(), flags, entries)) {
            outError = client.lastError();
            return plan;
        }

        const QString cleanRemoteBase = profile.remotePath.endsWith(QLatin1Char('/'))
            ? profile.remotePath.chopped(1)
            : profile.remotePath;

        for (const auto& re : entries) {
            if (re.isDirectory) continue;
            const QString rel = QString::fromStdString(re.relativePath);
            QString localDest;
            if (profile.organizeByYearMonth && re.mtimeMs > 0) {
                const QDateTime dt = QDateTime::fromMSecsSinceEpoch(re.mtimeMs);
                const QString fileName = QFileInfo(rel).fileName();
                localDest = QStringLiteral("%1/%2/%3/%4")
                                .arg(profile.localPath,
                                     dt.toString(QStringLiteral("yyyy")),
                                     dt.toString(QStringLiteral("MM")),
                                     fileName);
            } else {
                localDest = QDir(profile.localPath).filePath(rel);
            }

            if (profile.skipIdentical) {
                const QFileInfo fi(localDest);
                if (fi.exists() && fi.size() == re.sizeBytes) {
                    const qint64 localMtime = fi.lastModified().toMSecsSinceEpoch();
                    if (std::abs(localMtime - re.mtimeMs) <= 2000) continue;
                }
            }

            transfer::TransferEntry te;
            te.jobId = jobId.toStdString();
            te.deviceId = deviceId.toStdString();
            te.direction = transfer::Direction::PullToPc;
            te.sourcePath = QStringLiteral("%1/%2").arg(cleanRemoteBase, rel).toStdString();
            te.destPath = localDest.toStdString();
            te.sizeBytes = re.sizeBytes;
            te.mtimeMs = re.mtimeMs;
            plan.push_back(std::move(te));
        }
    } else {
        QDir baseDir(profile.localPath);
        if (!baseDir.exists()) {
            outError = QStringLiteral("La carpeta local no existe: %1").arg(profile.localPath);
            return plan;
        }
        const QString cleanRemoteBase = profile.remotePath.endsWith(QLatin1Char('/'))
            ? profile.remotePath.chopped(1)
            : profile.remotePath;

        QDirIterator it(profile.localPath, QDir::Files | (profile.excludeHidden ? QDir::NoFilter : QDir::Hidden),
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            if (profile.excludeHidden && fi.fileName().startsWith(QLatin1Char('.'))) continue;
            const QString rel = baseDir.relativeFilePath(fi.absoluteFilePath()).replace(QLatin1Char('\\'), QLatin1Char('/'));

            transfer::TransferEntry te;
            te.jobId = jobId.toStdString();
            te.deviceId = deviceId.toStdString();
            te.direction = transfer::Direction::PushToPhone;
            te.sourcePath = fi.absoluteFilePath().toStdString();
            te.destPath = QStringLiteral("%1/%2").arg(cleanRemoteBase, rel).toStdString();
            te.sizeBytes = fi.size();
            te.mtimeMs = fi.lastModified().toMSecsSinceEpoch();
            plan.push_back(std::move(te));
        }
    }

    return plan;
}

} // namespace fluxcopy::sync
