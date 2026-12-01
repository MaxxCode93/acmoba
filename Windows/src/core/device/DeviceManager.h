#pragma once

#include "core/device/AdbBridge.h"
#include "core/device/DeviceModels.h"
#include "core/device/MdnsDiscovery.h"

#include <QMap>
#include <QObject>
#include <QTimer>
#include <atomic>
#include <cstdint>
#include <vector>

namespace fluxcopy::app {
class AppConfig;
}

namespace fluxcopy::device {

class DeviceManager : public QObject {
    Q_OBJECT
public:
    explicit DeviceManager(app::AppConfig* config, QObject* parent = nullptr);
    ~DeviceManager() override;

    void start();
    void stop();
    void refreshNow();

    AdbBridge* adb() { return &adb_; }
    std::vector<DeviceEndpoint> devices() const;
    bool findDevice(const QString& deviceId, DeviceEndpoint& out) const;

    bool ensureEngineReady(const QString& deviceId, bool allowAutoLaunch, QString& outError);
    void shutdownIfAutoLaunched(const QString& deviceId);
    void registerSavedPin(const QString& deviceId, const QString& pin);
    void setManualEndpoint(const QString& host, uint16_t port, const QString& pin);

signals:
    void devicesChanged(std::vector<fluxcopy::device::DeviceEndpoint> devices);

private slots:
    void onAdbUpdated(std::vector<fluxcopy::device::AdbDeviceRecord> records);
    void onMdnsUpdated(std::vector<fluxcopy::device::MdnsServiceEntry> entries);
    void pollTelemetry();

private:
    void rebuildDeviceList();
    uint16_t allocateLocalPortForSerial(const QString& serial);
    bool probeFlx1Endpoint(DeviceEndpoint& ep, QString* outLastError = nullptr, int timeoutMs = 1200);

    app::AppConfig* config_{nullptr};
    AdbBridge adb_;
    MdnsDiscovery mdns_;
    QTimer pollTimer_;

    std::vector<AdbDeviceRecord> latestAdb_;
    std::vector<MdnsServiceEntry> latestMdns_;
    QMap<QString, uint16_t> serialToLocalPort_;
    QMap<QString, DeviceEndpoint> devicesById_;
    QMap<QString, bool> pcLaunchedById_;
    QMap<QString, bool> packageCacheBySerial_;
    QString manualHost_;
    uint16_t manualPort_{39876};
    QString manualPin_;
    std::atomic<bool> pollInFlight_{false};
    std::atomic<bool> stopped_{false};
};

} // namespace fluxcopy::device
