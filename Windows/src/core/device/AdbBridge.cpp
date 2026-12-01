#include "core/device/AdbBridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpSocket>
#include <chrono>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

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

bool readAdbStatusOnly(QTcpSocket& sock, int timeoutMs) {
    QByteArray status;
    if (!readExact(sock, status, 4, timeoutMs)) return false;
    return status == "OKAY";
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

void configureHiddenProcess(QProcess& proc) {
#ifdef Q_OS_WIN
    proc.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#else
    Q_UNUSED(proc);
#endif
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

    QStringList candidates;
    const auto env = QProcessEnvironment::systemEnvironment();
    for (const char* var : {"ANDROID_HOME", "ANDROID_SDK_ROOT", "ANDROID_SDK_HOME"}) {
        const QString val = env.value(QString::fromLatin1(var)).trimmed();
        if (!val.isEmpty()) {
            candidates << QDir(val).filePath(QStringLiteral("platform-tools/adb.exe"));
        }
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidates << QDir(appDir).filePath(QStringLiteral("adb.exe"))
                   << QDir(appDir).filePath(QStringLiteral("platform-tools/adb.exe"));
    }

    const QString localAppData = env.value(QStringLiteral("LOCALAPPDATA")).trimmed();
    if (!localAppData.isEmpty()) {
        candidates << QDir(localAppData).filePath(QStringLiteral("Android/Sdk/platform-tools/adb.exe"));
    }
    candidates << QDir::homePath() + QStringLiteral("/AppData/Local/Android/Sdk/platform-tools/adb.exe");

#ifdef Q_OS_WIN
    for (const QString& regKey : {
             QStringLiteral("HKEY_CURRENT_USER\\Software\\Android Studio"),
             QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Android Studio"),
             QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Android Studio")}) {
        QSettings reg(regKey, QSettings::NativeFormat);
        const QString sdk = reg.value(QStringLiteral("SdkPath")).toString().trimmed();
        if (!sdk.isEmpty()) {
            candidates << QDir(sdk).filePath(QStringLiteral("platform-tools/adb.exe"));
        }
    }
    for (const QChar drive : {QChar('C'), QChar('D'), QChar('E'), QChar('F')}) {
        const QString root = QString(drive) + QStringLiteral(":/");
        candidates << root + QStringLiteral("Install/Android/Sdk/platform-tools/adb.exe")
                   << root + QStringLiteral("Android/Sdk/platform-tools/adb.exe")
                   << root + QStringLiteral("Android/platform-tools/adb.exe")
                   << root + QStringLiteral("Sdk/platform-tools/adb.exe")
                   << root + QStringLiteral("platform-tools/adb.exe");
    }
#endif

    candidates << QDir::currentPath() + QStringLiteral("/adb.exe");

    for (const auto& c : candidates) {
        if (QFileInfo::exists(c)) {
            return QDir::toNativeSeparators(QFileInfo(c).absoluteFilePath());
        }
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

bool AdbBridge::ensureDaemonRunning() const {
    QTcpSocket probe;
    probe.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
    if (probe.waitForConnected(400)) {
        return true;
    }
    if (adbPath_.isEmpty()) return false;
    const auto res = runAdbCli({QStringLiteral("start-server")}, 5000);
    return res.ok;
}

bool AdbBridge::queryAdbDaemon(const QString& command, QString& outResponse, int timeoutMs) const {
    QTcpSocket sock;
    sock.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
    if (!sock.waitForConnected(timeoutMs)) return false;
    if (!sendAdbPacket(sock, command.toUtf8())) return false;
    return readAdbStatusAndFrame(sock, outResponse, true, timeoutMs);
}

bool AdbBridge::runAdbShellOverDaemon(const QString& serial,
                                       const QString& shellCmd,
                                       QString& outOutput,
                                       int timeoutMs) const {
    outOutput.clear();
    QTcpSocket sock;
    sock.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
    if (!sock.waitForConnected(1500)) return false;

    const QByteArray transport = QStringLiteral("host:transport:%1").arg(serial).toUtf8();
    if (!sendAdbPacket(sock, transport) || !readAdbStatusOnly(sock, 2000)) {
        return false;
    }

    const QByteArray cmd = QStringLiteral("shell:%1").arg(shellCmd).toUtf8();
    if (!sendAdbPacket(sock, cmd) || !readAdbStatusOnly(sock, 2000)) {
        return false;
    }

    QByteArray raw;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline && raw.size() < 512 * 1024) {
        if (sock.bytesAvailable() > 0) {
            raw.append(sock.readAll());
            continue;
        }
        if (sock.state() != QAbstractSocket::ConnectedState) break;
        if (!sock.waitForReadyRead(250)) {
            if (sock.state() != QAbstractSocket::ConnectedState) break;
        }
    }
    if (sock.bytesAvailable() > 0) {
        raw.append(sock.readAll());
    }
    outOutput = QString::fromUtf8(raw).trimmed();
    return true;
}

std::vector<AdbDeviceRecord> AdbBridge::listDevicesOnce() {
    ensureDaemonRunning();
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
            ensureDaemonRunning();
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
    configureHiddenProcess(proc);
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
    if (packageName == QLatin1String("cu.maxwell.fluxcopy")) {
        return !resolveFluxPackage(serial).isEmpty();
    }
    const QString cmd = QStringLiteral("pm path %1 2>/dev/null || pm list packages %1 2>/dev/null").arg(packageName);
    QString daemonOut;
    if (runAdbShellOverDaemon(serial, cmd, daemonOut, 4000)) {
        if (daemonOut.contains(QStringLiteral("package:"), Qt::CaseInsensitive)) {
            return true;
        }
    }

    const auto res = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"), QStringLiteral("pm"), QStringLiteral("path"), packageName
    }, 5000);
    if (res.ok && res.output.contains(QStringLiteral("package:"))) {
        return true;
    }
    const auto res2 = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"), QStringLiteral("pm"), QStringLiteral("list"), QStringLiteral("packages"), packageName
    }, 5000);
    return res2.ok && res2.output.contains(packageName);
}

QString AdbBridge::resolveFluxPackage(const QString& serial) {
    QString out;
    const QString cmd = QStringLiteral("pm list packages cu.maxwell.fluxcopy 2>/dev/null");
    if (!runAdbShellOverDaemon(serial, cmd, out, 4000)) {
        const auto res = runAdbCli({
            QStringLiteral("-s"), serial,
            QStringLiteral("shell"), QStringLiteral("pm"), QStringLiteral("list"), QStringLiteral("packages"),
            QStringLiteral("cu.maxwell.fluxcopy")
        }, 5000);
        if (res.ok) out = res.output;
    }

    const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    bool hasMain = false;
    bool hasDebug = false;
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line == QLatin1String("package:cu.maxwell.fluxcopy")) hasMain = true;
        else if (line == QLatin1String("package:cu.maxwell.fluxcopy.debug")) hasDebug = true;
    }
    if (hasMain) return QStringLiteral("cu.maxwell.fluxcopy");
    if (hasDebug) return QStringLiteral("cu.maxwell.fluxcopy.debug");
    return {};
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
    const QString cmd = QStringLiteral("host-serial:%1:killforward:tcp:%2").arg(serial).arg(localPort);
    QTcpSocket sock;
    sock.connectToHost(QString::fromLatin1(kAdbHost), kAdbPort);
    if (sock.waitForConnected(1200) && sendAdbPacket(sock, cmd.toUtf8())) {
        QString dummy;
        if (readAdbStatusAndFrame(sock, dummy, false, 1500)) {
            return true;
        }
    }
    const auto cli = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("forward"),
        QStringLiteral("--remove"),
        QStringLiteral("tcp:%1").arg(localPort)
    }, 3000);
    return cli.ok;
}

uint16_t AdbBridge::detectListeningFluxPort(const QString& serial, uint16_t preferredPort) {
    QString raw;
    if (!runAdbShellOverDaemon(serial, QStringLiteral("cat /proc/net/tcp6 /proc/net/tcp 2>/dev/null"), raw, 2500)) {
        const auto res = runAdbCli({
            QStringLiteral("-s"), serial,
            QStringLiteral("shell"),
            QStringLiteral("cat /proc/net/tcp6 /proc/net/tcp 2>/dev/null")
        }, 3000);
        if (!res.ok) return preferredPort;
        raw = res.output;
    }

    const QStringList lines = raw.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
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
    QString pkg = resolveFluxPackage(serial);
    if (pkg.isEmpty()) pkg = QStringLiteral("cu.maxwell.fluxcopy");

    auto looksOk = [](const QString& txt) {
        return !txt.contains(QStringLiteral("Error"), Qt::CaseInsensitive) &&
               !txt.contains(QStringLiteral("Exception"), Qt::CaseInsensitive) &&
               !txt.contains(QStringLiteral("Not allowed"), Qt::CaseInsensitive) &&
               !txt.contains(QStringLiteral("Permission Denial"), Qt::CaseInsensitive);
    };

    QString out;
    const QString svcComp = QStringLiteral("%1/cu.maxwell.fluxcopy.service.FluxCopyTransferService").arg(pkg);
    const QString fgUserCmd = QStringLiteral(
        "cmd deviceidle whitelist +%1 >/dev/null 2>&1; "
        "am start-foreground-service --user 0 -n %2 -a cu.maxwell.fluxcopy.action.REMOTE_START")
                                  .arg(pkg, svcComp);
    if (runAdbShellOverDaemon(serial, fgUserCmd, out, 4000) && looksOk(out)) {
        return true;
    }

    const QString fgCmd = QStringLiteral(
        "am start-foreground-service -n %1 -a cu.maxwell.fluxcopy.action.REMOTE_START").arg(svcComp);
    if (runAdbShellOverDaemon(serial, fgCmd, out, 4000) && looksOk(out)) {
        return true;
    }

    auto res = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"),
        QStringLiteral("am"), QStringLiteral("start-foreground-service"),
        QStringLiteral("-n"), svcComp,
        QStringLiteral("-a"), QStringLiteral("cu.maxwell.fluxcopy.action.REMOTE_START")
    }, 6000);
    if (res.ok && looksOk(res.output)) {
        return true;
    }

    return launchRemoteActivityFallback(serial, outError);
}

bool AdbBridge::launchRemoteActivityFallback(const QString& serial, QString& outError) {
    QString pkg = resolveFluxPackage(serial);
    if (pkg.isEmpty()) pkg = QStringLiteral("cu.maxwell.fluxcopy");

    auto looksOk = [](const QString& txt) {
        return !txt.contains(QStringLiteral("Error"), Qt::CaseInsensitive) &&
               !txt.contains(QStringLiteral("Exception"), Qt::CaseInsensitive) &&
               !txt.contains(QStringLiteral("Permission Denial"), Qt::CaseInsensitive);
    };

    QString out;
    const QString actComp = QStringLiteral("%1/cu.maxwell.fluxcopy.MainActivity").arg(pkg);
    const QString actUserCmd = QStringLiteral(
        "am start --user 0 -n %1 --ez cu.maxwell.fluxcopy.EXTRA_REMOTE_START true").arg(actComp);
    if (runAdbShellOverDaemon(serial, actUserCmd, out, 4000) && looksOk(out)) {
        return true;
    }

    const QString actCmd = QStringLiteral(
        "am start -n %1 --ez cu.maxwell.fluxcopy.EXTRA_REMOTE_START true").arg(actComp);
    if (runAdbShellOverDaemon(serial, actCmd, out, 4000) && looksOk(out)) {
        return true;
    }

    auto fallback = runAdbCli({
        QStringLiteral("-s"), serial,
        QStringLiteral("shell"),
        QStringLiteral("am"), QStringLiteral("start"),
        QStringLiteral("-n"), actComp,
        QStringLiteral("--ez"), QStringLiteral("cu.maxwell.fluxcopy.EXTRA_REMOTE_START"), QStringLiteral("true")
    }, 6000);
    if (fallback.ok && looksOk(fallback.output)) {
        return true;
    }

    outError = !fallback.error.isEmpty() ? fallback.error : (!fallback.output.isEmpty() ? fallback.output : out);
    return false;
}

QString AdbBridge::diagnoseLaunchState(const QString& serial, uint16_t preferredPort) {
    const QString pkg = resolveFluxPackage(serial);
    QString pidOut;
    if (!pkg.isEmpty()) {
        runAdbShellOverDaemon(serial, QStringLiteral("pidof %1 2>/dev/null").arg(pkg), pidOut, 2000);
    }
    const uint16_t port = detectListeningFluxPort(serial, preferredPort);
    return QStringLiteral("pkg=%1, pid=%2, puerto=%3")
        .arg(pkg.isEmpty() ? QStringLiteral("no-instalada") : pkg,
             pidOut.isEmpty() ? QStringLiteral("inactivo") : pidOut,
             QString::number(port));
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
