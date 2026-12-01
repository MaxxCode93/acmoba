#pragma once

#include "core/sync/SyncManager.h"

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <vector>

namespace fluxcopy::app {

enum class ThemeMode : int {
    System = 0,
    Light = 1,
    Dark = 2
};

class AppConfig : public QObject {
    Q_OBJECT
public:
    explicit AppConfig(QObject* parent = nullptr);

    ThemeMode themeMode() const;
    void setThemeMode(ThemeMode mode);

    bool enableMica() const;
    void setEnableMica(bool on);

    int parallelWorkers() const;
    void setParallelWorkers(int workers);

    int64_t burstThresholdBytes() const;
    void setBurstThresholdBytes(int64_t bytes);

    int ioBufferBytes() const;
    void setIoBufferBytes(int bytes);

    bool verifyXxHash64() const;
    void setVerifyXxHash64(bool on);

    bool preserveMtime() const;
    void setPreserveMtime(bool on);

    int speedLimitMbps() const;
    void setSpeedLimitMbps(int mbps);

    bool ignoreJunkFiles() const;
    void setIgnoreJunkFiles(bool on);

    bool ignoreHiddenFiles() const;
    void setIgnoreHiddenFiles(bool on);

    bool autoOrganizePhotos() const;
    void setAutoOrganizePhotos(bool on);

    QStringList customExclusions() const;
    void setCustomExclusions(const QStringList& patterns);

    uint16_t defaultPort() const;
    void setDefaultPort(uint16_t port);

    bool enableMdns() const;
    void setEnableMdns(bool on);

    bool autoLaunchAndroid() const;
    void setAutoLaunchAndroid(bool on);

    bool autoStopAndroid() const;
    void setAutoStopAndroid(bool on);

    QString adbExecutablePath() const;
    void setAdbExecutablePath(const QString& path);

    QString apkBundlePath() const;
    void setApkBundlePath(const QString& path);

    QString defaultReceiveFolder() const;
    void setDefaultReceiveFolder(const QString& path);

    QString rememberedPin(const QString& deviceId) const;
    void setRememberedPin(const QString& deviceId, const QString& pin);

    std::vector<sync::SyncProfile> syncProfiles() const;
    void setSyncProfiles(const std::vector<sync::SyncProfile>& profiles);

    QString databasePath() const;
    void resetDefaults();

signals:
    void themeChanged();
    void settingsChanged();

private:
    QSettings settings_;
};

} // namespace fluxcopy::app
