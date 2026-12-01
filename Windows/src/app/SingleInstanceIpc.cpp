#include "app/SingleInstanceIpc.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

namespace fluxcopy::app {

SingleInstanceIpc::SingleInstanceIpc(QObject* parent) : QObject(parent) {
    batchDebounce_.setSingleShot(true);
    batchDebounce_.setInterval(120);
    connect(&server_, &QLocalServer::newConnection, this, &SingleInstanceIpc::onNewConnection);
    connect(&batchDebounce_, &QTimer::timeout, this, &SingleInstanceIpc::flushPendingSend);
}

QString SingleInstanceIpc::serverName() {
    return QStringLiteral("FluxCopy_Desktop_SingleInstance_v1");
}

bool SingleInstanceIpc::trySendArgsToPrimary(const QStringList& args) {
    QLocalSocket sock;
    sock.connectToServer(serverName());
    if (!sock.waitForConnected(350)) {
        return false;
    }

    QStringList files;
    bool isSend = false;
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == QStringLiteral("--send") && i + 1 < args.size()) {
            isSend = true;
            files.append(args[++i]);
        } else if (isSend && !args[i].startsWith(QStringLiteral("--"))) {
            files.append(args[i]);
        }
    }

    QJsonObject obj;
    obj.insert(QStringLiteral("cmd"), isSend && !files.isEmpty() ? QStringLiteral("send") : QStringLiteral("show"));
    obj.insert(QStringLiteral("files"), QJsonArray::fromStringList(files));
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);

    sock.write(payload);
    sock.flush();
    sock.waitForBytesWritten(500);
    sock.disconnectFromServer();
    return true;
}

bool SingleInstanceIpc::startServer() {
    QLocalServer::removeServer(serverName());
    return server_.listen(serverName());
}

void SingleInstanceIpc::onNewConnection() {
    while (auto* client = server_.nextPendingConnection()) {
        connect(client, &QLocalSocket::readyRead, this, [this, client]() {
            const QByteArray data = client->readAll();
            const QJsonDocument doc = QJsonDocument::fromJson(data);
            if (doc.isObject()) {
                const QJsonObject obj = doc.object();
                const QString cmd = obj.value(QStringLiteral("cmd")).toString();
                if (cmd == QStringLiteral("send")) {
                    const QJsonArray arr = obj.value(QStringLiteral("files")).toArray();
                    for (const auto& v : arr) {
                        const QString p = v.toString();
                        if (!p.isEmpty() && !pendingPaths_.contains(p)) {
                            pendingPaths_.append(p);
                        }
                    }
                    batchDebounce_.start();
                } else {
                    emit showTrayFlyoutRequested();
                }
            }
            client->deleteLater();
        });
    }
}

void SingleInstanceIpc::flushPendingSend() {
    if (pendingPaths_.isEmpty()) return;
    QStringList batch = std::move(pendingPaths_);
    pendingPaths_.clear();
    emit sendFilesRequested(batch);
}

} // namespace fluxcopy::app
