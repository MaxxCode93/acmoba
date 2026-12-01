#include "core/device/DeviceManager.h"

#include "app/AppConfig.h"
#include "core/protocol/Flx1Client.h"

#include <QCoreApplication>
#include <QHostInfo>
#include <QPointer>
#include <QThread>
#include <QThreadPool>

namespace fluxcopy::device {

DeviceManager::DeviceManager(app::AppConfig* config, QObject* parent)
    : QObject(parent), config_(config), adb_(this), mdns_(this) {
    connect(&adb_, &AdbBridge::devicesUpdated, this, &DeviceManager::onAdbUpdated);
    connect(&mdns_, &MdnsDiscovery::servicesUpdated, this, &DeviceManager::onMdnsUpdated);
    connect(&pollTimer_, &QTimer::timeout, this, &DeviceManager::pollTelemetry);
}

DeviceManager::~DeviceManager() {
    stop();
}

void DeviceManager::start() {
    stopped_.store(false);
    adb_.setAdbExecutable(config_->adbExecutablePath());
    adb_.startTracking();
    if (config_->enableMdns()) {
        mdns_.start();
    }
    refreshNow();
    pollTimer_.start(5000);
}

void DeviceManager::stop() {
    stopped_.store(true);
    pollTimer_.stop();
    adb_.stopTracking();
    mdns_.stop();
}

void DeviceManager::refreshNow() {
    packageCacheBySerial_.clear();
    adb_.setAdbExecutable(config_->adbExecutablePath());
    latestAdb_ = adb_.listDevicesOnce();
    if (config_->enableMdns()) {
        mdns_.sendQuery();
        latestMdns_ = mdns_.currentServices();
    } else {
        latestMdns_.clear();
    }
    rebuildDeviceList();
}

void DeviceManager::onAdbUpdated(std::vector<AdbDeviceRecord> records) {
    latestAdb_ = std::move(records);
    rebuildDeviceList();
}

void DeviceManager::onMdnsUpdated(std::vector<MdnsServiceEntry> entries) {
    latestMdns_ = std::move(entries);
    rebuildDeviceList();
}

uint16_t DeviceManager::allocateLocalPortForSerial(const QString& serial) {
    if (serialToLocalPort_.contains(serial)) {
        return serialToLocalPort_.value(serial);
    }
    uint16_t candidate = config_->defaultPort();
    while (serialToLocalPort_.values().contains(candidate)) {
        ++candidate;
    }
    serialToLocalPort_.insert(serial, candidate);
    return candidate;
}

bool DeviceManager::probeFlx1Endpoint(DeviceEndpoint& ep, QString* outLastError, int timeoutMs) {
    protocol::Flx1Client client;
    const QString pin = !ep.savedPin.isEmpty() ? ep.savedPin : config_->rememberedPin(ep.id);
    if (!client.connectAndHandshake(ep.host, ep.port, protocol::Role::Control,
                                    QHostInfo::localHostName(), pin, timeoutMs)) {
        ep.engineOnline = false;
        if (outLastError) *outLastError = client.lastError();
        return false;
    }
    ep.engineOnline = true;
    if (!client.welcome().deviceName.empty()) {
        ep.displayName = QString::fromStdString(client.welcome().deviceName);
    }
    ep.totalStorageBytes = client.welcome().totalStorageBytes;
    ep.freeStorageBytes = client.welcome().freeStorageBytes;

    const auto metrics = client.deviceMetrics();
    if (metrics.ok) {
        ep.batteryPercent = metrics.batteryPercent;
        ep.batteryTempC = metrics.batteryTempC;
        ep.freeStorageBytes = metrics.freeStorageBytes;
    }

    const auto st = client.engineStatus();
    if (st.ok) {
        if (st.launchOrigin == protocol::LaunchOrigin::PcAuto) {
            ep.startedByPc = true;
            ep.lifecycle = LifecycleState::AutoLaunchedByPc;
        } else if (st.launchOrigin == protocol::LaunchOrigin::Manual) {
            ep.startedByPc = false;
            ep.lifecycle = LifecycleState::StartedManually;
        }
    } else if (pcLaunchedById_.value(ep.id, false)) {
        ep.startedByPc = true;
        ep.lifecycle = LifecycleState::AutoLaunchedByPc;
    } else {
        ep.lifecycle = LifecycleState::StartedManually;
    }
    return true;
}

void DeviceManager::rebuildDeviceList() {
    QMap<QString, DeviceEndpoint> nextMap;
    const uint16_t basePort = config_->defaultPort();

    for (const auto& rec : latestAdb_) {
        const QString id = QStringLiteral("adb:%1").arg(rec.serial);
        DeviceEndpoint ep = devicesById_.value(id);
        ep.id = id;
        ep.adbSerial = rec.serial;
        ep.modelCode = rec.model;
        if (ep.displayName.isEmpty()) ep.displayName = rec.model;
        ep.linkType = LinkType::UsbAdb;
        ep.host = QStringLiteral("127.0.0.1");
        ep.adbAuthorized = (rec.state == QStringLiteral("device"));
        ep.savedPin = config_->rememberedPin(id);

        if (ep.adbAuthorized) {
            const bool installed = packageCacheBySerial_.value(rec.serial, false)
                ? true
                : adb_.isPackageInstalled(rec.serial);
            if (installed) {
                packageCacheBySerial_.insert(rec.serial, true);
            }
            ep.appInstalled = installed;
            ep.hasFluxCopyApp = installed;

            if (installed) {
                const uint16_t localPort = allocateLocalPortForSerial(rec.serial);
                const uint16_t remotePort = adb_.detectListeningFluxPort(rec.serial, basePort);
                ep.port = localPort;
                ep.remotePort = remotePort;
                adb_.setupTcpForward(rec.serial, localPort, remotePort);
                probeFlx1Endpoint(ep);
                if (!ep.engineOnline) {
                    ep.lifecycle = LifecycleState::NotRunning;
                }
            }
        } else {
            ep.appInstalled = false;
            ep.hasFluxCopyApp = false;
        }

        nextMap.insert(id, ep);
    }

    for (const auto& svc : latestMdns_) {
        const QString id = QStringLiteral("wifi:%1").arg(svc.ipAddress);
        DeviceEndpoint ep = devicesById_.value(id);
        ep.id = id;
        ep.displayName = ep.displayName.isEmpty() ? svc.instanceName : ep.displayName;
        ep.linkType = LinkType::WifiMdns;
        ep.host = svc.ipAddress;
        ep.port = svc.port;
        ep.remotePort = svc.port;
        ep.appInstalled = true;
        ep.hasFluxCopyApp = true;
        ep.adbAuthorized = true;
        ep.savedPin = config_->rememberedPin(id);
        probeFlx1Endpoint(ep);
        nextMap.insert(id, ep);
    }

    if (!manualHost_.isEmpty()) {
        const QString id = QStringLiteral("manual:%1:%2").arg(manualHost_).arg(manualPort_);
        DeviceEndpoint ep;
        ep.id = id;
        ep.displayName = manualHost_;
        ep.linkType = LinkType::WifiMdns;
        ep.host = manualHost_;
        ep.port = manualPort_;
        ep.remotePort = manualPort_;
        ep.savedPin = manualPin_;
        if (probeFlx1Endpoint(ep)) {
            nextMap.insert(id, ep);
        }
    }

    devicesById_ = std::move(nextMap);
    emit devicesChanged(devices());
}

void DeviceManager::pollTelemetry() {
    if (stopped_.load() || devicesById_.isEmpty()) return;
    if (pollInFlight_.exchange(true)) return;

    struct PollJob {
        DeviceEndpoint ep;
        QString pin;
        bool knownPcLaunched{false};
    };
    std::vector<PollJob> jobs;
    jobs.reserve(static_cast<size_t>(devicesById_.size()));
    for (const auto& ep : devicesById_) {
        PollJob j;
        j.ep = ep;
        j.pin = !ep.savedPin.isEmpty() ? ep.savedPin : config_->rememberedPin(ep.id);
        j.knownPcLaunched = pcLaunchedById_.value(ep.id, false);
        jobs.push_back(std::move(j));
    }

    const uint16_t defaultPort = config_->defaultPort();
    const QString adbExec = adb_.adbExecutable();
    const QString hostName = QHostInfo::localHostName();
    const QPointer<DeviceManager> self(this);

    QThreadPool::globalInstance()->start([self, jobs = std::move(jobs), defaultPort, adbExec, hostName]() mutable {
        AdbBridge adbHelper;
        adbHelper.setAdbExecutable(adbExec);
        std::vector<DeviceEndpoint> updated;
        updated.reserve(jobs.size());

        for (auto& j : jobs) {
            auto& ep = j.ep;
            if (ep.linkType == LinkType::UsbAdb && ep.adbAuthorized && !ep.appInstalled) {
                if (adbHelper.isPackageInstalled(ep.adbSerial)) {
                    ep.appInstalled = true;
                    ep.hasFluxCopyApp = true;
                }
            }
            if (ep.hasFluxCopyApp && ep.adbAuthorized) {
                if (ep.linkType == LinkType::UsbAdb) {
                    ep.remotePort = adbHelper.detectListeningFluxPort(ep.adbSerial, defaultPort);
                    adbHelper.setupTcpForward(ep.adbSerial, ep.port, ep.remotePort);
                }
                protocol::Flx1Client client;
                if (client.connectAndHandshake(ep.host, ep.port, protocol::Role::Control, hostName, j.pin, 1200)) {
                    ep.engineOnline = true;
                    if (!client.welcome().deviceName.empty()) {
                        ep.displayName = QString::fromStdString(client.welcome().deviceName);
                    }
                    ep.totalStorageBytes = client.welcome().totalStorageBytes;
                    ep.freeStorageBytes = client.welcome().freeStorageBytes;

                    const auto metrics = client.deviceMetrics();
                    if (metrics.ok) {
                        ep.batteryPercent = metrics.batteryPercent;
                        ep.batteryTempC = metrics.batteryTempC;
                        ep.freeStorageBytes = metrics.freeStorageBytes;
                    }
                    const auto st = client.engineStatus();
                    if (st.ok) {
                        if (st.launchOrigin == protocol::LaunchOrigin::PcAuto) {
                            ep.startedByPc = true;
                            ep.lifecycle = LifecycleState::AutoLaunchedByPc;
                        } else if (st.launchOrigin == protocol::LaunchOrigin::Manual) {
                            ep.startedByPc = false;
                            ep.lifecycle = LifecycleState::StartedManually;
                        }
                    } else if (j.knownPcLaunched) {
                        ep.startedByPc = true;
                        ep.lifecycle = LifecycleState::AutoLaunchedByPc;
                    } else {
                        ep.lifecycle = LifecycleState::StartedManually;
                    }
                } else {
                    ep.engineOnline = false;
                }
            }
            updated.push_back(std::move(ep));
        }

        if (auto* core = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(core, [self, updated = std::move(updated)]() {
                if (!self) return;
                self->pollInFlight_.store(false);
                if (self->stopped_.load()) return;
                bool anyUpdated = false;
                for (const auto& ep : updated) {
                    if (self->devicesById_.contains(ep.id)) {
                        if (ep.appInstalled) {
                            self->packageCacheBySerial_.insert(ep.adbSerial, true);
                        }
                        self->devicesById_.insert(ep.id, ep);
                        anyUpdated = true;
                    }
                }
                if (anyUpdated) {
                    emit self->devicesChanged(self->devices());
                }
            }, Qt::QueuedConnection);
        }
    });
}

std::vector<DeviceEndpoint> DeviceManager::devices() const {
    std::vector<DeviceEndpoint> out;
    out.reserve(static_cast<size_t>(devicesById_.size()));
    for (const auto& ep : devicesById_) {
        out.push_back(ep);
    }
    return out;
}

bool DeviceManager::findDevice(const QString& deviceId, DeviceEndpoint& out) const {
    if (!devicesById_.contains(deviceId)) return false;
    out = devicesById_.value(deviceId);
    return true;
}

bool DeviceManager::ensureEngineReady(const QString& deviceId, bool allowAutoLaunch, QString& outError) {
    if (!devicesById_.contains(deviceId)) {
        outError = QStringLiteral("Dispositivo no encontrado");
        return false;
    }
    DeviceEndpoint ep = devicesById_.value(deviceId);
    if (!ep.hasFluxCopyApp) {
        outError = QStringLiteral("La app FluxCopy no está instalada en este dispositivo");
        return false;
    }

    if (ep.linkType == LinkType::UsbAdb) {
        ep.remotePort = adb_.detectListeningFluxPort(ep.adbSerial, config_->defaultPort());
        adb_.setupTcpForward(ep.adbSerial, ep.port, ep.remotePort);
    }

    QString probeErr;
    if (probeFlx1Endpoint(ep, &probeErr, 800)) {
        devicesById_.insert(deviceId, ep);
        emit devicesChanged(devices());
        return true;
    }
    if (probeErr.contains(QStringLiteral("PIN"), Qt::CaseInsensitive) ||
        probeErr.contains(QStringLiteral("Auth"), Qt::CaseInsensitive)) {
        outError = probeErr;
        return false;
    }

    if (!allowAutoLaunch || ep.linkType != LinkType::UsbAdb || !config_->autoLaunchAndroid()) {
        outError = QStringLiteral("El servidor FLX1 en el teléfono no está activo");
        return false;
    }

    if (!adb_.launchRemoteEngine(ep.adbSerial, outError)) {
        return false;
    }

    auto pollUntilReady = [&](int maxAttempts) -> bool {
        for (int attempt = 0; attempt < maxAttempts; ++attempt) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 40);
            QThread::msleep(180);
            const uint16_t detected = adb_.detectListeningFluxPort(ep.adbSerial, config_->defaultPort());
            if (detected != ep.remotePort || attempt == 0) {
                ep.remotePort = detected;
                adb_.setupTcpForward(ep.adbSerial, ep.port, ep.remotePort);
            }
            probeErr.clear();
            if (probeFlx1Endpoint(ep, &probeErr, 600)) {
                pcLaunchedById_.insert(deviceId, ep.startedByPc);
                devicesById_.insert(deviceId, ep);
                emit devicesChanged(devices());
                return true;
            }
            if (probeErr.contains(QStringLiteral("PIN"), Qt::CaseInsensitive) ||
                probeErr.contains(QStringLiteral("Auth"), Qt::CaseInsensitive)) {
                outError = probeErr;
                return false;
            }
        }
        return false;
    };

    if (pollUntilReady(8)) {
        return true;
    }
    if (!outError.isEmpty()) {
        return false;
    }

    QString fallbackErr;
    if (adb_.launchRemoteActivityFallback(ep.adbSerial, fallbackErr)) {
        if (pollUntilReady(30)) {
            return true;
        }
        if (!outError.isEmpty()) {
            return false;
        }
    }

    const QString diag = adb_.diagnoseLaunchState(ep.adbSerial, config_->defaultPort());
    outError = !fallbackErr.isEmpty()
        ? QStringLiteral("%1 (%2)").arg(fallbackErr, diag)
        : QStringLiteral("Tiempo de espera agotado al iniciar FluxCopy en el teléfono (%1)").arg(diag);
    return false;
}

void DeviceManager::shutdownIfAutoLaunched(const QString& deviceId) {
    if (!config_->autoStopAndroid() || !devicesById_.contains(deviceId)) return;
    DeviceEndpoint ep = devicesById_.value(deviceId);
    if (!ep.startedByPc && !pcLaunchedById_.value(deviceId, false)) return;

    protocol::Flx1Client client;
    const QString pin = !ep.savedPin.isEmpty() ? ep.savedPin : config_->rememberedPin(deviceId);
    if (client.connectAndHandshake(ep.host, ep.port, protocol::Role::Control,
                                   QHostInfo::localHostName(), pin, 2000)) {
        const auto res = client.engineShutdown(false);
        if (res.ok && res.willShutdown) {
            ep.engineOnline = false;
            ep.startedByPc = false;
            ep.lifecycle = LifecycleState::NotRunning;
            pcLaunchedById_.remove(deviceId);
            devicesById_.insert(deviceId, ep);
            emit devicesChanged(devices());
        }
    }
}

void DeviceManager::registerSavedPin(const QString& deviceId, const QString& pin) {
    config_->setRememberedPin(deviceId, pin);
    if (devicesById_.contains(deviceId)) {
        devicesById_[deviceId].savedPin = pin;
        emit devicesChanged(devices());
    }
}

void DeviceManager::setManualEndpoint(const QString& host, uint16_t port, const QString& pin) {
    manualHost_ = host.trimmed();
    manualPort_ = port;
    manualPin_ = pin;
    rebuildDeviceList();
}

} // namespace fluxcopy::device
