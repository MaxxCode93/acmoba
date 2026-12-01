#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace fluxcopy::device {

struct AdbDeviceRecord {
    QString serial;
    QString state;
    QString model;
    QString product;
};

struct AdbCommandResult {
    bool ok{false};
    int exitCode{-1};
    QString output;
    QString error;
};

class AdbBridge : public QObject {
    Q_OBJECT
public:
    explicit AdbBridge(QObject* parent = nullptr);
    ~AdbBridge() override;

    void setAdbExecutable(const QString& path);
    QString adbExecutable() const;
    static QString autoDetectAdbExecutable();

    void startTracking();
    void stopTracking();

    std::vector<AdbDeviceRecord> listDevicesOnce();
    bool isPackageInstalled(const QString& serial, const QString& packageName = QStringLiteral("cu.maxwell.fluxcopy"));
    QString resolveFluxPackage(const QString& serial);
    bool setupTcpForward(const QString& serial, uint16_t localPort, uint16_t remotePort);
    bool removeTcpForward(const QString& serial, uint16_t localPort);
    uint16_t detectListeningFluxPort(const QString& serial, uint16_t preferredPort);

    bool launchRemoteEngine(const QString& serial, QString& outError);
    bool launchRemoteActivityFallback(const QString& serial, QString& outError);
    QString diagnoseLaunchState(const QString& serial, uint16_t preferredPort);
    AdbCommandResult installApk(const QString& serial, const QString& apkPath);
    AdbCommandResult pushFileToDownloads(const QString& serial, const QString& localPath, const QString& fileName);

signals:
    void devicesUpdated(std::vector<fluxcopy::device::AdbDeviceRecord> records);

private:
    void trackerLoop();
    static std::vector<AdbDeviceRecord> parseDeviceLines(const QString& payload);
    AdbCommandResult runAdbCli(const QStringList& args, int timeoutMs = 15000) const;
    bool runAdbShellOverDaemon(const QString& serial, const QString& shellCmd, QString& outOutput, int timeoutMs = 4000) const;
    bool ensureDaemonRunning() const;
    bool queryAdbDaemon(const QString& command, QString& outResponse, int timeoutMs = 3000) const;

    QString adbPath_;
    std::atomic<bool> running_{false};
    std::thread trackerThread_;
};

} // namespace fluxcopy::device
