#include "core/device/AdbBridge.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpSocket>
#include <chrono>

namespace fluxcopy::device {

namespace {

constexpr char kAdbHost[] = "127.0.0.1";
constexpr uint16_t kAdbPort = 5037;

bool sendAdbPacket(QTcpSocket& sock, const QByteArray& payload) {
    const QByteArray lenHex = QByteArray::number(payload.size(), 16).rightJustified(4, '0');
    if (sock.write(lenHex) != 4 || sock.write(payload) != payload.size()) {
        return false;
    }
    return sock.waitForBytesWritten(3000);
}

bool readExact(QTcpSocket& sock, QByteArray& out, int n, int timeoutMs) {
    out.clear();
    out.reserve(n);
    while (out.size() < n) {
        if (sock.bytesAvailable() == 0 && !sock.waitForReadyRead(timeoutMs)) {
            return false;
        }
        const QByteArray chunk = sock.read(n - out.size());
        if (chunk.isEmpty()) return false;
        out.append(chunk);
    }
    return true;
}

bool readAdbStatusAndFrame(QTcpSocket& sock, QString& outPayload, bool hasLengthHeader, int timeoutMs) {
    QByteArray status;
    if (!readExact(sock, status, 4, timeoutMs)) return false;
    const bool ok = (status == "OKAY");
    if (!hasLengthHeader && ok) {
        outPayload.clear();
        return true;
    }
    QByteArray lenHex;
    if (!readExact(sock, lenHex, 4, timeoutMs)) return false;
    bool parsed = false;
    const int len = lenHex.toInt(&parsed, 16);
    if (!parsed || len < 0 || len > 1024 * 1024) return false;
    QByteArray body;
    if (len > 0 && !readExact(sock, body, len, timeoutMs)) return false;
    outPayload = QString::fromUtf8(body);
    return ok;
}

} // namespace

AdbBridge::AdbBridge(QObject* parent) : QObject(parent) {
    adbPath_ = autoDetectAdbExecutable();
}

AdbBridge::~AdbBridge() {
    stopTracking();
}

void AdbBridge::setAdbExecutable(const QString& path) {
    if (!path.trimmed().isEmpty()) {
        adbPath_ = path.trimmed();
    } else {
        adbPath_ = autoDetectAdbExecutable();
    }
}

QString AdbBridge::adbExecutable() const {
    return adbPath_;
}

QString AdbBridge::autoDetectAdbExecutable() {
    const QString inPath = QStandardPaths::findExecutable(QStringLiteral("adb"));
    if (!inPath.isEmpty()) return inPath;

    const QStringList candidates = {
        QDir::homePath() + QStringLiteral("/AppData/Local/Android/Sdk/platform-tools/adb.exe"),
        QStringLiteral("C:/Android/platform-tools/adb.exe"),
        QStringLiteral("C:/platform-tools/adb.exe"),
        QDir::currentPath() + QStringLiteral("/adb.exe")
    };
    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return QStringLiteral("adb");
}

void AdbBridge::startTracking() {
    if (running_.exchange(true)) return;
    trackerThread_ = std::thread(&AdbBridge::trackerLoop, this);
}

void AdbBridge::stopTracking() {
    if (!running_.exchange(false)) return;
    if (trackerThread_.joinable()) {
        trackerThread_.join();
    }
}

bool AdbBridge::queryAdbDaemon(const QString& command, QString& outResponse, int timeoutMs) const {
    QTcpSocket sock;
    sock.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
    if (!sock.waitForConnected(timeoutMs)) return false;
    if (!sendAdbPacket(sock, command.toUtf8())) return false;
    return readAdbStatusAndFrame(sock, outResponse, true, timeoutMs);
}

std::vector<AdbDeviceRecord> AdbBridge::listDevicesOnce() {
    QString body;
    if (queryAdbDaemon(QStringLiteral("host:devices-l"), body, 2000)) {
        return parseDeviceLines(body);
    }
    const auto cli = runAdbCli({QStringLiteral("devices"), QStringLiteral("-l")}, 3000);
    if (cli.ok) {
        return parseDeviceLines(cli.output);
    }
    return {};
}

void AdbBridge::trackerLoop() {
    while (running_.load(std::memory_order_relaxed)) {
        QTcpSocket sock;
        sock.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
        if (!sock.waitForConnected(1500)) {
            emit devicesUpdated(listDevicesOnce());
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            continue;
        }

        if (!sendAdbPacket(sock, QByteArrayLiteral("host:track-devices-l"))) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1200));
            continue;
        }

        QByteArray status;
        if (!readExact(sock, status, 4, 3000) || status != "OKAY") {
            std::this_thread::sleep_for(std::chrono::milliseconds(1200));
            continue;
        }

        while (running_.load(std::memory_order_relaxed) && sock.state() == QAbstractSocket::ConnectedState) {
            if (!sock.waitForReadyRead(1000)) {
                continue;
            }
            while (sock.bytesAvailable() >= 4) {
                QByteArray lenHex;
                if (!readExact(sock, lenHex, 4, 2000)) break;
                bool ok = false;
                const int len = lenHex.toInt(&ok, 16);
                if (!ok || len < 0 || len > 512 * 1024) break;
                QByteArray payload;
                if (len > 0 && !readExact(sock, payload, len, 2000)) break;
                emit devicesUpdated(parseDeviceLines(QString::fromUtf8(payload)));
            }
        }
    }
}

std::vector<AdbDeviceRecord> AdbBridge::parseDeviceLines(const QString& payload) {
    std::vector<AdbDeviceRecord> out;
    const QStringList lines = payload.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    static const QRegularExpression wsRe(QStringLiteral("\\s+"));

    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QStringLiteral("List of devices"))) continue;
        const QStringList parts = line.split(wsRe, Qt::SkipEmptyParts);
        if (parts.size() < 2) continue;

        AdbDeviceRecord rec;
        rec.serial = parts[0];
        rec.state = parts[1];
        for (int i = 2; i < parts.size(); ++i) {
            if (parts[i].startsWith(QStringLiteral("model:"))) {
                rec.model = parts[i].mid(6).replace(QLatin1Char('_'), QLatin1Char(' '));
            } else if (parts[i].startsWith(QStringLiteral("product:"))) {
                rec.product = parts[i].mid(8);
            }
        }
        if (rec.model.isEmpty()) rec.model = rec.serial;
        out.push_back(std::move(rec));
    }
    return out;
}

AdbCommandResult AdbBridge::runAdbCli(const QStringList& args, int timeoutMs) const {
    AdbCommandResult res;
    QProcess proc;
    proc.start(adbPath_, args);
    if (!proc.waitForStarted(3000)) {
        res.error = QStringLiteral("No se pudo ejecutar adb (%1)").arg(adbPath_);
        return res;
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        res.error = QStringLiteral("Timeout ejecutando adb");
        return res;
    }
    res.exitCode = proc.exitCode();
    res.output = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    res.error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    res.ok = (proc.exitStatus() == QProcess::NormalExit && res.exitCode == 0);
    return res;
}

bool AdbBridge::isPackageInstalled(const QString& serial, const QString& packageName) {
    const auto res = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"), QStringLiteral("pm"), QStringLiteral("path"), packageName
    }, 5000);
    return res.ok && res.output.contains(QStringLiteral("package:"));
}

bool AdbBridge::setupTcpForward(const QString& serial, uint16_t localPort, uint16_t remotePort) {
    const QString cmd = QStringLiteral("host-serial:%1:forward:tcp:%2;tcp:%3")
                            .arg(serial)
                            .arg(localPort)
                            .arg(remotePort);
    QTcpSocket sock;
    sock.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
    if (sock.waitForConnected(1500) && sendAdbPacket(sock, cmd.toUtf8())) {
        QString dummy;
        if (readAdbStatusAndFrame(sock, dummy, false, 2000)) {
            return true;
        }
    }
    const auto cli = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("forward"),
        QStringLiteral("tcp:%1").arg(localPort),
        QStringLiteral("tcp:%1").arg(remotePort)
    }, 4000);
    return cli.ok;
}

bool AdbBridge::removeTcpForward(const QString& serial, uint16_t localPort) {
    const auto cli = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("forward"),
        QStringLiteral("--remove"),
        QStringLiteral("tcp:%1").arg(localPort)
    }, 3000);
    return cli.ok;
}

uint16_t AdbBridge::detectListeningFluxPort(const QString& serial, uint16_t preferredPort) {
    // Check /proc/net/tcp6 or /proc/net/tcp on the phone for any listening socket in preferred..preferred+15
    const auto res = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"),
        QStringLiteral("cat /proc/net/tcp6 /proc/net/tcp 2>/dev/null")
    }, 3000);
    if (!res.ok) return preferredPort;

    const QStringList lines = res.output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (uint16_t p = preferredPort; p <= preferredPort + 15; ++p) {
        const QString hexPort = QStringLiteral(":%1 ").arg(p, 4, 16, QLatin1Char('0')).toUpper();
        for (const QString& line : lines) {
            if (line.contains(hexPort, Qt::CaseInsensitive) && line.contains(QStringLiteral(" 0A "))) {
                return p;
            }
        }
    }
    return preferredPort;
}

bool AdbBridge::launchRemoteEngine(const QString& serial, QString& outError) {
    auto res = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"),
        QStringLiteral("am"), QStringLiteral("start-foreground-service"),
        QStringLiteral("-n"), QStringLiteral("cu.maxwell.fluxcopy/.service.FluxCopyTransferService"),
        QStringLiteral("-a"), QStringLiteral("cu.maxwell.fluxcopy.action.REMOTE_START")
    }, 6000);
    if (res.ok && !res.output.contains(QStringLiteral("Error"), Qt::CaseInsensitive)) {
        return true;
    }

    auto fallback = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"),
        QStringLiteral("am"), QStringLiteral("start"),
        QStringLiteral("-n"), QStringLiteral("cu.maxwell.fluxcopy/.MainActivity"),
        QStringLiteral("--ez"), QStringLiteral("cu.maxwell.fluxcopy.EXTRA_REMOTE_START"), QStringLiteral("true")
    }, 6000);
    if (fallback.ok) {
        return true;
    }

    outError = !fallback.error.isEmpty() ? fallback.error : (!res.error.isEmpty() ? res.error : res.output);
    return false;
}

AdbCommandResult AdbBridge::installApk(const QString& serial, const QString& apkPath) {
    return runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("install"), QStringLiteral("-r"), QStringLiteral("-g"), apkPath
    }, 60000);
}

AdbCommandResult AdbBridge::pushFileToDownloads(const QString& serial, const QString& localPath, const QString& fileName) {
    return runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("push"), localPath, QStringLiteral("/sdcard/Download/%1").arg(fileName)
    }, 60000);
}

} // namespace fluxcopy::device
