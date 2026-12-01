#include "app/AppConfig.h"

#include "core/device/AdbBridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <algorithm>

namespace fluxcopy::app {

AppConfig::AppConfig(QObject* parent)
    : QObject(parent),
      settings_(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Maxwell"), QStringLiteral("FluxCopy")) {}

ThemeMode AppConfig::themeMode() const {
    return static_cast<ThemeMode>(settings_.value(QStringLiteral("ui/themeMode"), static_cast<int>(ThemeMode::System)).toInt());
}

void AppConfig::setThemeMode(ThemeMode mode) {
    if (themeMode() == mode) return;
    settings_.setValue(QStringLiteral("ui/themeMode"), static_cast<int>(mode));
    settings_.sync();
    emit themeChanged();
    emit settingsChanged();
}

bool AppConfig::enableMica() const {
    return settings_.value(QStringLiteral("ui/enableMica"), true).toBool();
}

void AppConfig::setEnableMica(bool on) {
    settings_.setValue(QStringLiteral("ui/enableMica"), on);
    emit themeChanged();
    emit settingsChanged();
}

int AppConfig::parallelWorkers() const {
    return std::clamp(settings_.value(QStringLiteral("perf/parallelWorkers"), 8).toInt(), 1, 16);
}

void AppConfig::setParallelWorkers(int workers) {
    settings_.setValue(QStringLiteral("perf/parallelWorkers"), std::clamp(workers, 1, 16));
    emit settingsChanged();
}

int64_t AppConfig::burstThresholdBytes() const {
    return settings_.value(QStringLiteral("perf/burstThresholdBytes"), 2LL * 1024LL * 1024LL).toLongLong();
}

void AppConfig::setBurstThresholdBytes(int64_t bytes) {
    settings_.setValue(QStringLiteral("perf/burstThresholdBytes"), static_cast<qint64>(bytes));
    emit settingsChanged();
}

int AppConfig::ioBufferBytes() const {
    return std::clamp(settings_.value(QStringLiteral("perf/ioBufferBytes"), 1024 * 1024).toInt(), 262144, 4194304);
}

void AppConfig::setIoBufferBytes(int bytes) {
    settings_.setValue(QStringLiteral("perf/ioBufferBytes"), std::clamp(bytes, 262144, 4194304));
    emit settingsChanged();
}

bool AppConfig::verifyXxHash64() const {
    return settings_.value(QStringLiteral("perf/verifyXxHash64"), true).toBool();
}

void AppConfig::setVerifyXxHash64(bool on) {
    settings_.setValue(QStringLiteral("perf/verifyXxHash64"), on);
    emit settingsChanged();
}

bool AppConfig::preserveMtime() const {
    return settings_.value(QStringLiteral("perf/preserveMtime"), true).toBool();
}

void AppConfig::setPreserveMtime(bool on) {
    settings_.setValue(QStringLiteral("perf/preserveMtime"), on);
    emit settingsChanged();
}

int AppConfig::speedLimitMbps() const {
    return std::max(0, settings_.value(QStringLiteral("perf/speedLimitMbps"), 0).toInt());
}

void AppConfig::setSpeedLimitMbps(int mbps) {
    settings_.setValue(QStringLiteral("perf/speedLimitMbps"), std::max(0, mbps));
    emit settingsChanged();
}

bool AppConfig::ignoreJunkFiles() const {
    return settings_.value(QStringLiteral("rules/ignoreJunk"), true).toBool();
}

void AppConfig::setIgnoreJunkFiles(bool on) {
    settings_.setValue(QStringLiteral("rules/ignoreJunk"), on);
    emit settingsChanged();
}

bool AppConfig::ignoreHiddenFiles() const {
    return settings_.value(QStringLiteral("rules/ignoreHidden"), true).toBool();
}

void AppConfig::setIgnoreHiddenFiles(bool on) {
    settings_.setValue(QStringLiteral("rules/ignoreHidden"), on);
    emit settingsChanged();
}

bool AppConfig::autoOrganizePhotos() const {
    return settings_.value(QStringLiteral("rules/autoOrganizePhotos"), false).toBool();
}

void AppConfig::setAutoOrganizePhotos(bool on) {
    settings_.setValue(QStringLiteral("rules/autoOrganizePhotos"), on);
    emit settingsChanged();
}

QStringList AppConfig::customExclusions() const {
    return settings_.value(QStringLiteral("rules/customExclusions"), QStringList{QStringLiteral("*.tmp"), QStringLiteral("Thumbs.db")}).toStringList();
}

void AppConfig::setCustomExclusions(const QStringList& patterns) {
    settings_.setValue(QStringLiteral("rules/customExclusions"), patterns);
    emit settingsChanged();
}

uint16_t AppConfig::defaultPort() const {
    return static_cast<uint16_t>(std::clamp(settings_.value(QStringLiteral("net/defaultPort"), 39876).toInt(), 1024, 65535));
}

void AppConfig::setDefaultPort(uint16_t port) {
    settings_.setValue(QStringLiteral("net/defaultPort"), static_cast<int>(port));
    emit settingsChanged();
}

bool AppConfig::enableMdns() const {
    return settings_.value(QStringLiteral("net/enableMdns"), true).toBool();
}

void AppConfig::setEnableMdns(bool on) {
    settings_.setValue(QStringLiteral("net/enableMdns"), on);
    emit settingsChanged();
}

bool AppConfig::autoLaunchAndroid() const {
    return settings_.value(QStringLiteral("lifecycle/autoLaunchAndroid"), true).toBool();
}

void AppConfig::setAutoLaunchAndroid(bool on) {
    settings_.setValue(QStringLiteral("lifecycle/autoLaunchAndroid"), on);
    emit settingsChanged();
}

bool AppConfig::autoStopAndroid() const {
    return settings_.value(QStringLiteral("lifecycle/autoStopAndroid"), true).toBool();
}

void AppConfig::setAutoStopAndroid(bool on) {
    settings_.setValue(QStringLiteral("lifecycle/autoStopAndroid"), on);
    emit settingsChanged();
}

QString AppConfig::adbExecutablePath() const {
    const QString stored = settings_.value(QStringLiteral("paths/adbExecutable")).toString();
    return stored.isEmpty() ? device::AdbBridge::autoDetectAdbExecutable() : stored;
}

void AppConfig::setAdbExecutablePath(const QString& path) {
    settings_.setValue(QStringLiteral("paths/adbExecutable"), path.trimmed());
    emit settingsChanged();
}

QString AppConfig::apkBundlePath() const {
    const QString stored = settings_.value(QStringLiteral("paths/apkBundle")).toString();
    if (!stored.isEmpty()) return stored;
    const QString besideExe = QCoreApplication::applicationDirPath() + QStringLiteral("/FluxCopy.apk");
    return besideExe;
}

void AppConfig::setApkBundlePath(const QString& path) {
    settings_.setValue(QStringLiteral("paths/apkBundle"), path.trimmed());
    emit settingsChanged();
}

QString AppConfig::defaultReceiveFolder() const {
    const QString fallback = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + QStringLiteral("/FluxCopy");
    return settings_.value(QStringLiteral("paths/receiveFolder"), fallback).toString();
}

void AppConfig::setDefaultReceiveFolder(const QString& path) {
    settings_.setValue(QStringLiteral("paths/receiveFolder"), path.trimmed());
    emit settingsChanged();
}

QString AppConfig::rememberedPin(const QString& deviceId) const {
    return settings_.value(QStringLiteral("pins/%1").arg(deviceId)).toString();
}

void AppConfig::setRememberedPin(const QString& deviceId, const QString& pin) {
    settings_.setValue(QStringLiteral("pins/%1").arg(deviceId), pin);
    settings_.sync();
}

std::vector<sync::SyncProfile> AppConfig::syncProfiles() const {
    const QByteArray raw = settings_.value(QStringLiteral("sync/profilesJson")).toByteArray();
    std::vector<sync::SyncProfile> out;
    if (raw.isEmpty()) {
        sync::SyncProfile cam;
        cam.id = QStringLiteral("camera_backup");
        cam.name = QStringLiteral("Respaldo Cámara DCIM → PC");
        cam.remotePath = QStringLiteral("/storage/emulated/0/DCIM/Camera");
        cam.localPath = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/FluxCopy Camera");
        cam.direction = sync::SyncDirection::PhoneToPc;
        cam.organizeByYearMonth = true;
        cam.excludeJunk = true;
        cam.excludeHidden = true;
        cam.skipIdentical = true;
        out.push_back(cam);
        return out;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    for (const auto& val : doc.array()) {
        const QJsonObject obj = val.toObject();
        sync::SyncProfile p;
        p.id = obj.value(QStringLiteral("id")).toString();
        p.name = obj.value(QStringLiteral("name")).toString();
        p.remotePath = obj.value(QStringLiteral("remotePath")).toString();
        p.localPath = obj.value(QStringLiteral("localPath")).toString();
        p.direction = static_cast<sync::SyncDirection>(obj.value(QStringLiteral("direction")).toInt());
        p.organizeByYearMonth = obj.value(QStringLiteral("organizeByYearMonth")).toBool();
        p.excludeJunk = obj.value(QStringLiteral("excludeJunk")).toBool(true);
        p.excludeHidden = obj.value(QStringLiteral("excludeHidden")).toBool(true);
        p.skipIdentical = obj.value(QStringLiteral("skipIdentical")).toBool(true);
        out.push_back(std::move(p));
    }
    return out;
}

void AppConfig::setSyncProfiles(const std::vector<sync::SyncProfile>& profiles) {
    QJsonArray arr;
    for (const auto& p : profiles) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), p.id);
        obj.insert(QStringLiteral("name"), p.name);
        obj.insert(QStringLiteral("remotePath"), p.remotePath);
        obj.insert(QStringLiteral("localPath"), p.localPath);
        obj.insert(QStringLiteral("direction"), static_cast<int>(p.direction));
        obj.insert(QStringLiteral("organizeByYearMonth"), p.organizeByYearMonth);
        obj.insert(QStringLiteral("excludeJunk"), p.excludeJunk);
        obj.insert(QStringLiteral("excludeHidden"), p.excludeHidden);
        obj.insert(QStringLiteral("skipIdentical"), p.skipIdentical);
        arr.append(obj);
    }
    settings_.setValue(QStringLiteral("sync/profilesJson"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
    settings_.sync();
    emit settingsChanged();
}

QString AppConfig::databasePath() const {
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dataDir + QStringLiteral("/fluxcopy_queue.db");
}

void AppConfig::resetDefaults() {
    settings_.clear();
    settings_.sync();
    emit themeChanged();
    emit settingsChanged();
}

} // namespace fluxcopy::app
