#pragma once

#include "core/device/DeviceModels.h"
#include "core/protocol/Flx1Client.h"

#include <QMutex>
#include <QString>
#include <memory>

namespace fluxcopy::transfer {

class SessionPool {
public:
    SessionPool() = default;
    ~SessionPool();

    void configure(const device::DeviceEndpoint& endpoint, const QString& pin);
    void closeAll();

    std::unique_ptr<protocol::Flx1Client> openControlClient(QString& outError);
    std::unique_ptr<protocol::Flx1Client> openWorkerClient(QString& outError);

    const device::DeviceEndpoint& endpoint() const noexcept { return endpoint_; }

private:
    std::unique_ptr<protocol::Flx1Client> connectRole(protocol::Role role, QString& outError);

    QMutex mutex_;
    device::DeviceEndpoint endpoint_;
    QString pin_;
};

} // namespace fluxcopy::transfer
