#include "core/transfer/SessionPool.h"

#include <QHostInfo>
#include <QMutexLocker>

namespace fluxcopy::transfer {

SessionPool::~SessionPool() {
    closeAll();
}

void SessionPool::configure(const device::DeviceEndpoint& endpoint, const QString& pin) {
    QMutexLocker lock(&mutex_);
    endpoint_ = endpoint;
    pin_ = pin;
}

void SessionPool::closeAll() {
    QMutexLocker lock(&mutex_);
}

std::unique_ptr<protocol::Flx1Client> SessionPool::openControlClient(QString& outError) {
    return connectRole(protocol::Role::Control, outError);
}

std::unique_ptr<protocol::Flx1Client> SessionPool::openWorkerClient(QString& outError) {
    return connectRole(protocol::Role::DataWorker, outError);
}

std::unique_ptr<protocol::Flx1Client> SessionPool::connectRole(protocol::Role role, QString& outError) {
    device::DeviceEndpoint ep;
    QString pin;
    {
        QMutexLocker lock(&mutex_);
        ep = endpoint_;
        pin = pin_;
    }

    auto client = std::make_unique<protocol::Flx1Client>();
    const QString pcName = QHostInfo::localHostName().isEmpty()
        ? QStringLiteral("Windows PC")
        : QHostInfo::localHostName();
    if (!client->connectAndHandshake(ep.host, ep.port, role, pcName, pin, 6000)) {
        outError = client->lastError();
        return nullptr;
    }
    return client;
}

} // namespace fluxcopy::transfer
